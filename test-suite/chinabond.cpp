/* -*- mode: c++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*- */

/*
 Copyright (C) 2026 QuantLib Contributors

 This file is part of QuantLib, a free-software/open-source library
 for financial quantitative analysts and developers - http://quantlib.org/

 QuantLib is free software: you can redistribute it and/or modify it
 under the terms of the QuantLib license.  You should have received a
 copy of the license along with this program; if not, please email
 <quantlib-dev@lists.sf.net>. The license is also available online at
 <https://www.quantlib.org/license.shtml>.

 This program is distributed in the hope that it will be useful, but WITHOUT
 ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 FOR A PARTICULAR PURPOSE.  See the license for more details.
*/

#include "toplevelfixture.hpp"
#include "utilities.hpp"
#include <ql/cashflows/coupon.hpp>
#include <ql/currencies/asia.hpp>
#include <ql/indexes/ibor/fr007.hpp>
#include <ql/indexes/ibor/lpr.hpp>
#include <ql/indexes/ibor/shibor.hpp>
#include <ql/instruments/bonds/chinabond.hpp>
#include <ql/pricingengines/bond/bondfunctions.hpp>
#include <ql/pricingengines/bond/chinabondfunctions.hpp>
#include <ql/pricingengines/bond/discountingbondengine.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/calendars/china.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>
#include <ql/time/daycounters/actualactual.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace QuantLib;
using namespace boost::unit_test_framework;

namespace {

    struct CalendarResetGuard {
        Calendar cal;
        explicit CalendarResetGuard(Calendar c) : cal(std::move(c)) {}
        ~CalendarResetGuard() { cal.resetAddedAndRemovedHolidays(); }
    };

    struct TempFileGuard {
        std::filesystem::path path;
        explicit TempFileGuard(std::filesystem::path p) : path(std::move(p)) {}
        ~TempFileGuard() {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    };

}

BOOST_FIXTURE_TEST_SUITE(QuantLibTests, TopLevelFixture)

BOOST_AUTO_TEST_SUITE(ChinaBondTests)

BOOST_AUTO_TEST_CASE(testChinaCalendarExternalConfig) {
    BOOST_TEST_MESSAGE("Testing China calendar external config loading...");

    const std::string configText =
        "\xEF\xBB\xBF"
        "# China 2028 overrides\n"
        "\n"
        "date,type\r\n"
        "2028-01-03,holiday # New Year\r\n"
        "2028-01-22,working_weekend\n"
        "2028-01-26 h\n"
        "2028-01-29 workday\n"
        "2028-01-30,w\n";

    // Isolated loading via stream does not mutate global China(China::IB)
    std::istringstream iss(configText);
    Calendar isolatedIb = China::fromStream(China::IB, iss);
    Calendar globalIb = China(China::IB);

    BOOST_CHECK(isolatedIb.isHoliday(Date(3, January, 2028)));
    BOOST_CHECK(isolatedIb.isBusinessDay(Date(22, January, 2028)));
    BOOST_CHECK(isolatedIb.isHoliday(Date(26, January, 2028)));
    BOOST_CHECK(isolatedIb.isBusinessDay(Date(29, January, 2028)));
    BOOST_CHECK(isolatedIb.isBusinessDay(Date(30, January, 2028)));

    BOOST_CHECK(globalIb.isBusinessDay(Date(3, January, 2028)));
    BOOST_CHECK(globalIb.isHoliday(Date(22, January, 2028)));

    // Isolated loading via file for China::IB and China::SSE
    std::filesystem::path tempPath =
        std::filesystem::temp_directory_path() / "quantlib_china_cal_test.csv";
    TempFileGuard fileGuard(tempPath);
    {
        std::ofstream out(tempPath, std::ios::binary);
        out << configText;
    }

    China fileIb(China::IB, tempPath.string());
    BOOST_CHECK(fileIb.isHoliday(Date(3, January, 2028)));
    BOOST_CHECK(fileIb.isBusinessDay(Date(22, January, 2028)));

    China fileSse(China::SSE, tempPath.string());
    BOOST_CHECK(fileSse.isHoliday(Date(3, January, 2028)));
    BOOST_CHECK(fileSse.isBusinessDay(Date(22, January, 2028)));
    BOOST_CHECK(China(China::SSE).isBusinessDay(Date(3, January, 2028)));

    // Global loading updates shared China(China::IB) instance
    {
        CalendarResetGuard resetGuard{ China(China::IB) };
        China::loadCalendarFile(China::IB, tempPath.string());
        BOOST_CHECK(China(China::IB).isHoliday(Date(3, January, 2028)));
        BOOST_CHECK(China(China::IB).isBusinessDay(Date(22, January, 2028)));
    }
    BOOST_CHECK(China(China::IB).isBusinessDay(Date(3, January, 2028)));
    BOOST_CHECK(China(China::IB).isHoliday(Date(22, January, 2028)));

    // Invalid lines must fail loudly with QuantLib::Error
    std::istringstream badType("2028-02-01,unknown_type\n");
    BOOST_CHECK_THROW(China::fromStream(China::IB, badType), QuantLib::Error);

    std::istringstream badDate("2028-13-45,holiday\n");
    BOOST_CHECK_THROW(China::fromStream(China::IB, badDate), QuantLib::Error);

    std::istringstream badCols("2028-02-01\n");
    BOOST_CHECK_THROW(China::fromStream(China::IB, badCols), QuantLib::Error);
}

BOOST_AUTO_TEST_CASE(testChinaWorkingWeekendBondBehavior) {
    BOOST_TEST_MESSAGE("Testing China::IB working weekend bond behavior...");

    Calendar ib = China(China::IB);

    // 2026 working weekends built into China::IB
    BOOST_CHECK(ib.isBusinessDay(Date(4, January, 2026)));
    BOOST_CHECK(ib.isBusinessDay(Date(14, February, 2026)));
    BOOST_CHECK(ib.isBusinessDay(Date(28, February, 2026)));

    // T+1 settlement from Wed 2025-12-31 lands on Sun 2026-01-04 (working weekend)
    ChinaFixedRateBond janBond(1, 100.0,
                               Date(1, January, 2025), Date(1, January, 2030),
                               Annual, 0.025, China::IB);
    BOOST_CHECK_EQUAL(janBond.settlementDate(Date(31, December, 2025)), Date(4, January, 2026));
    // Coupon theoretically on Thu 2026-01-01 postpones Following to Sun 2026-01-04
    BOOST_CHECK_EQUAL(janBond.cashflows()[0]->date(), Date(4, January, 2026));

    // Coupon theoretically on Sat 2026-02-28 (working weekend) stays on Sat 2026-02-28
    ChinaFixedRateBond febBond(1, 100.0,
                               Date(28, February, 2025), Date(28, February, 2028),
                               Annual, 0.024, China::IB);
    BOOST_CHECK_EQUAL(febBond.cashflows()[0]->date(), Date(28, February, 2026));
    // T+1 settlement from Fri 2026-02-13 lands on Sat 2026-02-14 (working weekend)
    BOOST_CHECK_EQUAL(febBond.settlementDate(Date(13, February, 2026)), Date(14, February, 2026));

    // FRN fixing date with fixingDays = 1 steps back onto working weekend Sat 2026-02-14
    auto shibor3m = ext::make_shared<Shibor>(Period(3, Months));
    Date fixingDate = shibor3m->fixingDate(Date(16, February, 2026));
    BOOST_CHECK_EQUAL(fixingDate, Date(14, February, 2026));
}

BOOST_AUTO_TEST_CASE(testChinaBondDayCounter) {
    BOOST_TEST_MESSAGE("Testing Actual/Actual (ChinaBond) day counter...");

    DayCounter dc = ActualActual(ActualActual::ChinaBond);
    BOOST_CHECK_EQUAL(dc.name(), "Actual/Actual (ChinaBond)");

    // Backward anniversary stepping (TY = 366 across leap year anniversary [2023-09-15, 2024-09-15])
    Real yf1 = dc.yearFraction(Date(15, March, 2024), Date(15, September, 2024));
    QL_CHECK_CLOSE(yf1, Real(184.0 / 366.0), 1.0e-12);

    // Multi-year backward: m = 2, upper = 2024-06-01, lower = 2023-06-01 (366 days)
    Real yf2 = dc.yearFraction(Date(15, January, 2024), Date(1, June, 2026));
    QL_CHECK_CLOSE(yf2, Real(2.0 + 138.0 / 366.0), 1.0e-12);

    // Feb 29 maturity anniversary stability
    Real yf3 = dc.yearFraction(Date(1, March, 2026), Date(29, February, 2028));
    QL_CHECK_CLOSE(yf3, Real(1.0 + 364.0 / 365.0), 1.0e-12);

    // Forward anniversary stepping (bullet bond accrual)
    Date refStart(15, May, 2023);
    Date refEnd(15, May, 2026);
    QL_CHECK_CLOSE(dc.yearFraction(refStart, refEnd, refStart, refEnd), Real(3.0), 1.0e-12);

    Date dMid1(1, March, 2024);
    Real expectedMid1 = Real(dMid1 - refStart) / 366.0;
    QL_CHECK_CLOSE(dc.yearFraction(refStart, dMid1, refStart, refEnd), expectedMid1, 1.0e-12);

    Date dMid2(15, August, 2024);
    Real expectedMid2 = 1.0 + Real(dMid2 - Date(15, May, 2024)) / 365.0;
    QL_CHECK_CLOSE(dc.yearFraction(refStart, dMid2, refStart, refEnd), expectedMid2, 1.0e-12);

    // Sub-year bullet spanning leap day
    Date subStart(1, December, 2023);
    Date subEnd(31, May, 2024);
    QL_CHECK_CLOSE(dc.yearFraction(subStart, subEnd, subStart, subEnd),
                   Real(182.0 / 366.0), 1.0e-12);
}

BOOST_AUTO_TEST_CASE(testChinaFixedRateBond) {
    BOOST_TEST_MESSAGE("Testing ChinaFixedRateBond pricing, yield, holidays, and risk...");

    // 1. Multi-period semi-annual CGB (f = 2, C = 3.0%, 2023-03-15 -> 2028-03-15)
    Date settle(15, June, 2025);
    Settings::instance().evaluationDate() = settle;
    ChinaFixedRateBond semiBond(0, 100.0,
                                Date(15, March, 2023), Date(15, March, 2028),
                                Semiannual, 0.03, China::IB);

    Rate yTest = 0.025;
    // Current period [2025-03-15, 2025-09-15] has TS = 184, d = 92, w = 92/184 = 0.5
    Real w = Real(Date(15, September, 2025) - settle) /
             Real(Date(15, September, 2025) - Date(15, March, 2025));
    Real expectedDirty = 0.0;
    Real c = 1.5;
    for (Size i = 1; i <= 6; ++i) {
        Real cf = (i == 6) ? (100.0 + c) : c;
        expectedDirty += cf / std::pow(1.0 + yTest / 2.0, w + Real(i - 1));
    }
    Real expectedAI = c * Real(settle - Date(15, March, 2025)) /
                      Real(Date(15, September, 2025) - Date(15, March, 2025));
    QL_CHECK_CLOSE(semiBond.accruedAmount(settle), expectedAI, 1.0e-10);
    QL_CHECK_CLOSE(semiBond.chinaDirtyPrice(yTest, settle), expectedDirty, 1.0e-10);
    QL_CHECK_CLOSE(semiBond.chinaCleanPrice(yTest, settle), expectedDirty - expectedAI, 1.0e-10);
    QL_CHECK_CLOSE(semiBond.chinaYield({ expectedDirty - expectedAI, Bond::Price::Clean }, settle),
                   yTest, 1.0e-9);

    // 2. Final coupon period across leap year (TY = 366, simple interest)
    Date finalSettle(15, April, 2024);
    ChinaFixedRateBond finalBond(0, 100.0,
                                 Date(15, March, 2020), Date(15, September, 2024),
                                 Semiannual, 0.03, China::IB);
    Real dRem = Real(Date(15, September, 2024) - finalSettle);
    Real expectedFinalDirty = 101.5 / (1.0 + yTest * dRem / 366.0);
    QL_CHECK_CLOSE(finalBond.chinaDirtyPrice(yTest, finalSettle), expectedFinalDirty, 1.0e-10);
    QL_CHECK_CLOSE(finalBond.chinaYield({ expectedFinalDirty, Bond::Price::Dirty }, finalSettle),
                   yTest, 1.0e-10);

    // 3. Holiday postponement: Oct 1, 2025 -> Oct 9, 2025 on China::IB
    ChinaFixedRateBond holBond(1, 100.0,
                               Date(1, April, 2024), Date(1, April, 2027),
                               Semiannual, 0.028, China::IB);
    Date sep30(30, September, 2025);
    Date oct9(9, October, 2025);
    BOOST_CHECK_EQUAL(holBond.settlementDate(sep30), oct9);
    // Half-open [Oct 1, Oct 9) = 8 days accrued in the new period
    Real expectedOct9AI = 1.4 * 8.0 / Real(Date(1, April, 2026) - Date(1, October, 2025));
    QL_CHECK_CLOSE(holBond.accruedAmount(oct9), expectedOct9AI, 1.0e-10);

    // Theoretical vs adjusted dates yield-to-price comparison on Sep 30, 2025
    ChinaBondFunctions::Conventions theoConv =
        ChinaBondFunctions::Conventions::interbank(Semiannual, true);
    ChinaBondFunctions::Conventions adjConv =
        ChinaBondFunctions::Conventions::interbank(Semiannual, false);
    Real dpTheo = ChinaBondFunctions::dirtyPrice(holBond, 0.03, sep30, theoConv);
    Real dpAdj = ChinaBondFunctions::dirtyPrice(holBond, 0.03, sep30, adjConv);
    BOOST_CHECK(dpAdj < dpTheo);
    // Round-trip works for adjusted dates too
    QL_CHECK_CLOSE(ChinaBondFunctions::yield(holBond, { dpAdj, Bond::Price::Dirty }, sep30, adjConv),
                   0.03, 1.0e-9);

    // 4. Accrued interest rounding options
    ChinaFixedRateBond round4Bond(1, 100.0,
                                  Date(1, April, 2024), Date(1, April, 2027),
                                  Semiannual, 0.028, China::IB,
                                  Calendar(), DayCounter(), DayCounter(),
                                  Following, 100.0, Date(), ClosestRounding(4));
    ChinaFixedRateBond round5Bond(1, 100.0,
                                  Date(1, April, 2024), Date(1, April, 2027),
                                  Semiannual, 0.028, China::IB,
                                  Calendar(), DayCounter(), DayCounter(),
                                  Following, 100.0, Date(), ClosestRounding(5));
    QL_CHECK_CLOSE(round4Bond.accruedAmount(oct9), ClosestRounding(4)(expectedOct9AI), 1.0e-12);
    QL_CHECK_CLOSE(round5Bond.accruedAmount(oct9), ClosestRounding(5)(expectedOct9AI), 1.0e-12);

    // 5. Analytical risk measures vs central finite differences (multi-period & final period)
    Real eps = 1.0e-6;
    Real epsConv = 1.0e-4;
    for (const auto& pair : std::vector<std::pair<const ChinaFixedRateBond*, Date>>{
             { &semiBond, settle }, { &finalBond, finalSettle } }) {
        const ChinaFixedRateBond& b = *pair.first;
        const Date& s = pair.second;
        Real p0 = b.chinaDirtyPrice(yTest, s);
        Real pUp = b.chinaDirtyPrice(yTest + eps, s);
        Real pDn = b.chinaDirtyPrice(yTest - eps, s);
        Real pUpC = b.chinaDirtyPrice(yTest + epsConv, s);
        Real pDnC = b.chinaDirtyPrice(yTest - epsConv, s);
        Real fdModDur = -(pUp - pDn) / (2.0 * eps * p0);
        Real fdConv = (pUpC - 2.0 * p0 + pDnC) / (epsConv * epsConv * p0);
        Real fdBpv = b.chinaDirtyPrice(yTest + 0.0001, s) - p0;

        QL_CHECK_CLOSE(b.chinaDuration(yTest, Duration::Modified, s), fdModDur, 1.0e-5);
        QL_CHECK_CLOSE(b.chinaConvexity(yTest, s), fdConv, 1.0e-4);
        QL_CHECK_CLOSE(b.chinaBasisPointValue(yTest, s), fdBpv, 1.0e-5);

        Real yvbp = ChinaBondFunctions::yieldValueBasisPoint(b, yTest, s, b.chinaConventions());
        Real expectedYvbp = -0.01 / (fdModDur * p0);
        QL_CHECK_CLOSE(yvbp, expectedYvbp, 1.0e-5);
    }
}

BOOST_AUTO_TEST_CASE(testChinaIBvsSSEAccruedInterest) {
    BOOST_TEST_MESSAGE("Testing China::IB vs China::SSE accrued interest differences...");

    Date start(15, March, 2023);
    Date maturity(15, March, 2028);

    ChinaFixedRateBond ibBond(1, 100.0, start, maturity, Semiannual, 0.04, China::IB);
    ChinaFixedRateBond sseBond(1, 100.0, start, maturity, Semiannual, 0.04, China::SSE);

    // Both markets pay exact 2.00 periodic coupons for f = 2, C = 4%
    QL_CHECK_CLOSE(ibBond.cashflows()[0]->amount(), 2.0, 1.0e-12);
    QL_CHECK_CLOSE(sseBond.cashflows()[0]->amount(), 2.0, 1.0e-12);

    // 184-day period [2025-03-15, 2025-09-15]: on 2025-09-14 SSE overshoots the 2.00 coupon
    Date d183(14, September, 2025);
    QL_CHECK_CLOSE(ibBond.accruedAmount(d183), Real(2.0 * 183.0 / 184.0), 1.0e-10);
    QL_CHECK_CLOSE(sseBond.accruedAmount(d183), Real(4.0 * 183.0 / 365.0), 1.0e-10);
    BOOST_CHECK(sseBond.accruedAmount(d183) > 2.0);

    // Leap period crossing Feb 29, 2024: SSE skips Feb 29, IB includes it
    Date mar1(1, March, 2024);
    QL_CHECK_CLOSE(ibBond.accruedAmount(mar1), Real(2.0 * 168.0 / 182.0), 1.0e-10);
    QL_CHECK_CLOSE(sseBond.accruedAmount(mar1), Real(4.0 * 167.0 / 365.0), 1.0e-10);

    // Friday trade 2025-10-17: IB settles Mon 2025-10-20 (T+1 biz day),
    // SSE default accrual ends Sat 2025-10-18 (T+1 calendar day, inclusive of trade day Fri)
    Settings::instance().evaluationDate() = Date(17, October, 2025);
    Date sep15(15, September, 2025);
    Date sep15Next(15, March, 2026);
    Real ibFriExpected = 2.0 * Real(Date(20, October, 2025) - sep15) / Real(sep15Next - sep15);
    Real sseFriExpected = 4.0 * Real(Date(18, October, 2025) - sep15) / 365.0;
    QL_CHECK_CLOSE(ibBond.accruedAmount(), ibFriExpected, 1.0e-10);
    QL_CHECK_CLOSE(sseBond.accruedAmount(), sseFriExpected, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(testChinaDiscountBond) {
    BOOST_TEST_MESSAGE("Testing ChinaDiscountBond pricing, accrual modes, and sensitivities...");

    // 1. 182-day discount CGB with issuePrice = 99.00
    Date start(10, January, 2025);
    Date maturity(11, July, 2025);
    Date settle(11, April, 2025);
    Settings::instance().evaluationDate() = settle;

    ChinaDiscountBond discWithIssue(0, 100.0, start, maturity, 99.0, China::IB,
                                    Calendar(), DayCounter(), Following, 100.0,
                                    Date(8, January, 2025));
    ChinaDiscountBond discZero(0, 100.0, start, maturity, Null<Real>(), China::IB);

    Rate y = 0.02;
    Real expectedDirty = 100.0 / (1.0 + y * 91.0 / 365.0);
    Real expectedAI = (100.0 - 99.0) * 91.0 / 182.0;

    QL_CHECK_CLOSE(discWithIssue.accruedAmount(settle), expectedAI, 1.0e-10);
    QL_CHECK_SMALL(discZero.accruedAmount(settle), 1.0e-12);
    QL_CHECK_CLOSE(discWithIssue.chinaDirtyPrice(y, settle), expectedDirty, 1.0e-10);
    QL_CHECK_CLOSE(discWithIssue.chinaCleanPrice(y, settle), expectedDirty - expectedAI, 1.0e-10);
    QL_CHECK_CLOSE(discZero.chinaCleanPrice(y, settle), expectedDirty, 1.0e-10);
    QL_CHECK_CLOSE(
        discWithIssue.chinaYield({ expectedDirty - expectedAI, Bond::Price::Clean }, settle),
        y, 1.0e-10);

    // 2. Remaining maturity > 1Y uses annual compounding
    Date longMaturity(10, January, 2027);
    ChinaDiscountBond longDisc(0, 100.0, start, longMaturity, 96.0, China::IB);
    Real T = ActualActual(ActualActual::ChinaBond).yearFraction(settle, longMaturity);
    BOOST_CHECK(T > 1.0);
    Real expectedLongDirty = 100.0 / std::pow(1.0 + y, T);
    QL_CHECK_CLOSE(longDisc.chinaDirtyPrice(y, settle), expectedLongDirty, 1.0e-10);
    QL_CHECK_CLOSE(longDisc.chinaYield({ expectedLongDirty, Bond::Price::Dirty }, settle),
                   y, 1.0e-10);

    // 3. Act/365 NCD with adjusted maturity date (holiday postponement Oct 1 -> Oct 9, 2025)
    ChinaDiscountBond ncdAdj(0, 100.0, Date(1, April, 2025), Date(1, October, 2025),
                             Null<Real>(), China::IB, Calendar(), Actual365Fixed(),
                             Following, 100.0, Date(), Rounding(), false);
    Date ncdSettle(1, July, 2025);
    Real expectedNcdDirty = 100.0 / (1.0 + y * Real(Date(9, October, 2025) - ncdSettle) / 365.0);
    QL_CHECK_CLOSE(ncdAdj.chinaDirtyPrice(y, ncdSettle), expectedNcdDirty, 1.0e-10);

    // 4. Finite-difference sensitivities on both <=1Y and >1Y
    Real eps = 1.0e-6;
    Real epsConv = 1.0e-4;
    for (const ChinaDiscountBond* bp : { &discWithIssue, &longDisc }) {
        Real p0 = bp->chinaDirtyPrice(y, settle);
        Real pUp = bp->chinaDirtyPrice(y + eps, settle);
        Real pDn = bp->chinaDirtyPrice(y - eps, settle);
        Real pUpC = bp->chinaDirtyPrice(y + epsConv, settle);
        Real pDnC = bp->chinaDirtyPrice(y - epsConv, settle);
        Real fdModDur = -(pUp - pDn) / (2.0 * eps * p0);
        Real fdConv = (pUpC - 2.0 * p0 + pDnC) / (epsConv * epsConv * p0);
        QL_CHECK_CLOSE(bp->chinaDuration(y, Duration::Modified, settle), fdModDur, 1.0e-5);
        QL_CHECK_CLOSE(bp->chinaConvexity(y, settle), fdConv, 1.0e-4);
    }
}

BOOST_AUTO_TEST_CASE(testChinaBulletBond) {
    BOOST_TEST_MESSAGE("Testing ChinaBulletBond pricing and regime transition...");

    Date start(15, May, 2023);
    Date maturity(15, May, 2026);
    Rate coupon = 0.03;

    ChinaBulletBond bullet(0, 100.0, start, maturity, coupon, China::IB);
    // Exact 3 years => FV = 100 * (1 + 3 * 0.03) = 109.0
    Real expectedCoupon = 100.0 * 3.0 * coupon;
    QL_CHECK_CLOSE(bullet.cashflows()[0]->amount(), expectedCoupon, 1.0e-10);

    // > 1Y remaining: compounded
    Date sLong(15, August, 2024);
    Real TLong = ActualActual(ActualActual::ChinaBond).yearFraction(sLong, maturity);
    BOOST_CHECK(TLong > 1.0);
    Rate y = 0.026;
    Real expectedLongDirty = 109.0 / std::pow(1.0 + y, TLong);
    QL_CHECK_CLOSE(bullet.chinaDirtyPrice(y, sLong), expectedLongDirty, 1.0e-10);
    QL_CHECK_CLOSE(bullet.chinaYield({ expectedLongDirty, Bond::Price::Dirty }, sLong),
                   y, 1.0e-10);

    // <= 1Y remaining: simple
    Date sShort(15, November, 2025);
    Real TShort = ActualActual(ActualActual::ChinaBond).yearFraction(sShort, maturity);
    BOOST_CHECK(TShort <= 1.0);
    Real expectedShortDirty = 109.0 / (1.0 + y * TShort);
    QL_CHECK_CLOSE(bullet.chinaDirtyPrice(y, sShort), expectedShortDirty, 1.0e-10);
    QL_CHECK_CLOSE(bullet.chinaYield({ expectedShortDirty, Bond::Price::Dirty }, sShort),
                   y, 1.0e-10);

    // Sub-year SCP under Actual/365 (Fixed)
    ChinaBulletBond scp(0, 100.0, Date(1, March, 2025), Date(28, August, 2025),
                        0.02, China::IB, Calendar(), Actual365Fixed());
    Date scpSettle(30, May, 2025);
    Real expectedScpAI = 100.0 * 0.02 * 90.0 / 365.0;
    QL_CHECK_CLOSE(scp.accruedAmount(scpSettle), expectedScpAI, 1.0e-10);
}

BOOST_AUTO_TEST_CASE(testChinaFloatingRateBondAndIndexes) {
    BOOST_TEST_MESSAGE("Testing LPR, FR007, Shibor indexes and ChinaFloatingRateBond...");

    // Index metadata and clone()
    auto lpr1y = ext::make_shared<LPR1Y>();
    auto lpr5y = ext::make_shared<LPR5Y>();
    auto fr007 = ext::make_shared<FR007>();
    auto shibor3m = ext::make_shared<Shibor>(Period(3, Months));

    BOOST_CHECK_EQUAL(lpr1y->currency(), CNYCurrency());
    BOOST_CHECK_EQUAL(lpr1y->tenor(), Period(1, Years));
    BOOST_CHECK_EQUAL(lpr5y->tenor(), Period(5, Years));
    BOOST_CHECK_EQUAL(lpr1y->fixingDays(), Natural(1));
    BOOST_CHECK_EQUAL(lpr1y->dayCounter(), Actual365Fixed());
    BOOST_CHECK_EQUAL(lpr1y->fixingCalendar(), China(China::IB));
    BOOST_CHECK(lpr1y->clone(Handle<YieldTermStructure>())->tenor() == Period(1, Years));

    BOOST_CHECK_EQUAL(fr007->currency(), CNYCurrency());
    BOOST_CHECK_EQUAL(fr007->tenor(), Period(7, Days));
    BOOST_CHECK_EQUAL(fr007->fixingDays(), Natural(1));
    BOOST_CHECK_EQUAL(fr007->dayCounter(), Actual365Fixed());
    BOOST_CHECK_EQUAL(fr007->fixingCalendar(), China(China::IB));
    BOOST_CHECK(fr007->clone(Handle<YieldTermStructure>())->tenor() == Period(7, Days));

    // Floating-rate bond using Shibor(3M)
    Date today(15, April, 2025);
    Settings::instance().evaluationDate() = today;

    Handle<YieldTermStructure> curve(flatRate(today, 0.02, Actual365Fixed()));
    auto fwdShibor = ext::make_shared<Shibor>(Period(3, Months), curve);
    fwdShibor->addFixing(Date(14, March, 2025), 0.019);

    ChinaFloatingRateBond frn(0, 100.0,
                              Date(15, March, 2025), Date(15, March, 2028),
                              Quarterly, fwdShibor, 0.0040, 1.0, China::IB);
    auto engine = ext::make_shared<DiscountingBondEngine>(curve);
    frn.setPricingEngine(engine);

    Rate refRate = 0.0185;
    Spread dm = 0.0035;
    Real cleanP = frn.chinaCleanPrice(dm, refRate, today);
    Real dirtyP = frn.chinaDirtyPrice(dm, refRate, today);
    QL_CHECK_CLOSE(dirtyP - cleanP, frn.accruedAmount(today), 1.0e-10);
    QL_CHECK_CLOSE(frn.discountMargin({ cleanP, Bond::Price::Clean }, refRate, today),
                   dm, 1.0e-9);
    QL_CHECK_CLOSE(frn.discountMargin({ dirtyP, Bond::Price::Dirty }, refRate, today),
                   dm, 1.0e-9);

    // Market-agnostic BondFunctions::discountMargin round-trip check
    Real stdDm = BondFunctions::discountMargin(
        frn, { frn.dirtyPrice(), Bond::Price::Dirty }, refRate,
        ActualActual(ActualActual::ISMA), Compounded, Quarterly, today);
    BOOST_CHECK(std::isfinite(stdDm));

    // Spread duration, convexity, and BPV vs finite differences
    Real eps = 1.0e-6;
    Real epsConv = 1.0e-4;
    Real pUp = frn.chinaDirtyPrice(dm + eps, refRate, today);
    Real pDn = frn.chinaDirtyPrice(dm - eps, refRate, today);
    Real pUpC = frn.chinaDirtyPrice(dm + epsConv, refRate, today);
    Real pDnC = frn.chinaDirtyPrice(dm - epsConv, refRate, today);
    Real fdSpreadDur = -(pUp - pDn) / (2.0 * eps * dirtyP);
    Real fdSpreadConv = (pUpC - 2.0 * dirtyP + pDnC) / (epsConv * epsConv * dirtyP);
    Real fdSpreadBpv = frn.chinaDirtyPrice(dm + 0.0001, refRate, today) - dirtyP;

    QL_CHECK_CLOSE(frn.spreadDuration(dm, refRate, today), fdSpreadDur, 1.0e-5);
    QL_CHECK_CLOSE(frn.spreadConvexity(dm, refRate, today), fdSpreadConv, 1.0e-4);
    QL_CHECK_CLOSE(frn.spreadBasisPointValue(dm, refRate, today), fdSpreadBpv, 1.0e-5);

    // Final coupon period FRN discount margin round-trip
    Date finalFrnSettle(15, January, 2028);
    Settings::instance().evaluationDate() = finalFrnSettle;
    fwdShibor->addFixing(Date(14, December, 2027), 0.021);
    Real finalDirty = frn.chinaDirtyPrice(dm, refRate, finalFrnSettle);
    QL_CHECK_CLOSE(frn.discountMargin({ finalDirty, Bond::Price::Dirty }, refRate, finalFrnSettle),
                   dm, 1.0e-9);
}

BOOST_AUTO_TEST_CASE(testObservability) {
    BOOST_TEST_MESSAGE("Testing observability of China bond instruments...");

    Date today(15, April, 2025);
    Settings::instance().evaluationDate() = today;

    auto rateQuote = ext::make_shared<SimpleQuote>(0.025);
    Handle<YieldTermStructure> curve(flatRate(today, rateQuote, Actual365Fixed()));
    auto engine = ext::make_shared<DiscountingBondEngine>(curve);

    auto shibor3m = ext::make_shared<Shibor>(Period(3, Months), curve);
    shibor3m->addFixing(Date(14, March, 2025), 0.020);

    ChinaFixedRateBond fixedBond(1, 100.0, Date(15, March, 2025), Date(15, March, 2030),
                                 Annual, 0.03, China::IB);
    ChinaDiscountBond discBond(1, 100.0, Date(15, March, 2025), Date(15, March, 2026),
                               98.0, China::IB);
    ChinaBulletBond bulletBond(1, 100.0, Date(15, March, 2025), Date(15, March, 2028),
                               0.028, China::IB);
    ChinaFloatingRateBond frnBond(1, 100.0, Date(15, March, 2025), Date(15, March, 2028),
                                  Quarterly, shibor3m, 0.003, 1.0, China::IB);

    fixedBond.setPricingEngine(engine);
    discBond.setPricingEngine(engine);
    bulletBond.setPricingEngine(engine);
    frnBond.setPricingEngine(engine);

    Real fixedNpv1 = fixedBond.NPV();
    Real discNpv1 = discBond.NPV();
    Real bulletNpv1 = bulletBond.NPV();
    Real frnNpv1 = frnBond.NPV();

    // Moving the discount curve quote must invalidate and move every bond's NPV
    rateQuote->setValue(0.035);
    BOOST_CHECK(fixedBond.NPV() < fixedNpv1);
    BOOST_CHECK(discBond.NPV() < discNpv1);
    BOOST_CHECK(bulletBond.NPV() < bulletNpv1);
    BOOST_CHECK(frnBond.NPV() != frnNpv1);

    // Moving evaluationDate must update clean/dirty prices and accrued interest
    Real discCleanBefore = discBond.cleanPrice();
    Settings::instance().evaluationDate() = Date(15, May, 2025);
    BOOST_CHECK(discBond.cleanPrice() != discCleanBefore);
}

BOOST_AUTO_TEST_CASE(testChinaExchangeDayCounter) {
    BOOST_TEST_MESSAGE("Testing Actual/365 (China Exchange) day counter...");

    DayCounter dc = Actual365Fixed(Actual365Fixed::ChinaExchange);
    BOOST_CHECK_EQUAL(dc.name(), "Actual/365 (China Exchange)");

    // Leap-year boundary checks in 2024: Feb 28 accrues 1 day, Feb 29 accrues 0 days
    BOOST_CHECK_EQUAL(dc.dayCount(Date(1, January, 2024), Date(28, February, 2024)), 58);
    BOOST_CHECK_EQUAL(dc.dayCount(Date(1, January, 2024), Date(29, February, 2024)), 59);
    BOOST_CHECK_EQUAL(dc.dayCount(Date(1, January, 2024), Date(1, March, 2024)), 59);
    BOOST_CHECK_EQUAL(dc.dayCount(Date(1, January, 2024), Date(2, March, 2024)), 60);

    BOOST_CHECK_EQUAL(dc.dayCount(Date(28, February, 2024), Date(29, February, 2024)), 1);
    BOOST_CHECK_EQUAL(dc.dayCount(Date(29, February, 2024), Date(1, March, 2024)), 0);

    // Reversed dates are antisymmetric
    BOOST_CHECK_EQUAL(dc.dayCount(Date(29, February, 2024), Date(28, February, 2024)), -1);
    BOOST_CHECK_EQUAL(dc.dayCount(Date(1, March, 2024), Date(29, February, 2024)), 0);

    // Multi-year exact fraction skipping Feb 29, 2024
    QL_CHECK_CLOSE(dc.yearFraction(Date(15, May, 2023), Date(15, May, 2026)), Real(3.0), 1.0e-12);

    // Cross-leap semi-annual period
    QL_CHECK_CLOSE(dc.yearFraction(Date(15, September, 2023), Date(1, March, 2024)),
                   Real(167.0 / 365.0), 1.0e-12);
}

BOOST_AUTO_TEST_CASE(testChinaSSEFixedRateBond) {
    BOOST_TEST_MESSAGE("Testing ChinaSSEFixedRateBond pricing, yield, holidays, and risk...");

    Date start(15, March, 2023);
    Date maturity(15, March, 2028);
    ChinaSSEFixedRateBond sseBond(1, 100.0, start, maturity, Semiannual, 0.04);

    BOOST_CHECK_EQUAL(sseBond.market(), China::SSE);
    // Periodic coupon remains exact C / f = 2.00
    QL_CHECK_CLOSE(sseBond.cashflows()[0]->amount(), 2.0, 1.0e-12);

    // Trade-date leap-day progression in 2024 (default accrual end = evaluationDate + 1)
    Settings::instance().evaluationDate() = Date(27, February, 2024);
    QL_CHECK_CLOSE(sseBond.accruedAmount(), Real(4.0 * 166.0 / 365.0), 1.0e-10);
    Settings::instance().evaluationDate() = Date(28, February, 2024);
    QL_CHECK_CLOSE(sseBond.accruedAmount(), Real(4.0 * 167.0 / 365.0), 1.0e-10);
    Settings::instance().evaluationDate() = Date(29, February, 2024);
    QL_CHECK_CLOSE(sseBond.accruedAmount(), Real(4.0 * 167.0 / 365.0), 1.0e-10);
    Settings::instance().evaluationDate() = Date(1, March, 2024);
    QL_CHECK_CLOSE(sseBond.accruedAmount(), Real(4.0 * 168.0 / 365.0), 1.0e-10);

    // Friday trade consistency: default date across price/yield/accrued is Sat Oct 18, 2025
    Date fri(17, October, 2025);
    Date sat(18, October, 2025);
    Date mon(20, October, 2025);
    Settings::instance().evaluationDate() = fri;
    Rate yTest = 0.025;
    Real defDirty = sseBond.chinaDirtyPrice(yTest);
    Real defClean = sseBond.chinaCleanPrice(yTest);
    Real defAccrued = sseBond.accruedAmount();
    QL_CHECK_CLOSE(defDirty - defClean, defAccrued, 1.0e-10);
    QL_CHECK_CLOSE(sseBond.chinaYield({ defClean, Bond::Price::Clean }), yTest, 1.0e-9);
    QL_CHECK_CLOSE(defDirty, sseBond.chinaDirtyPrice(yTest, sat), 1.0e-12);
    QL_CHECK_CLOSE(defClean, sseBond.chinaCleanPrice(yTest, sat), 1.0e-12);
    BOOST_CHECK(std::fabs(defAccrued - sseBond.accruedAmount(mon)) > 1.0e-4);

    // Working weekends are holidays on China(China::SSE)
    ChinaSSEFixedRateBond janBond(1, 100.0,
                                  Date(1, January, 2025), Date(1, January, 2030),
                                  Annual, 0.025);
    BOOST_CHECK_EQUAL(janBond.cashflows()[0]->date(), Date(5, January, 2026));

    ChinaSSEFixedRateBond febBond(1, 100.0,
                                  Date(28, February, 2025), Date(28, February, 2028),
                                  Annual, 0.024);
    BOOST_CHECK_EQUAL(febBond.cashflows()[0]->date(), Date(2, March, 2026));

    // Final-period simple D / 365 across leap year 2024 (distinct from IB's D / 366)
    Date finalSettle(15, April, 2024);
    ChinaSSEFixedRateBond finalBond(0, 100.0,
                                    Date(15, March, 2020), Date(15, September, 2024),
                                    Semiannual, 0.03);
    Real dRem = Real(Date(15, September, 2024) - finalSettle);
    Real expectedFinalDirty = 101.5 / (1.0 + yTest * dRem / 365.0);
    QL_CHECK_CLOSE(finalBond.chinaDirtyPrice(yTest, finalSettle), expectedFinalDirty, 1.0e-10);
    QL_CHECK_CLOSE(finalBond.chinaYield({ expectedFinalDirty, Bond::Price::Dirty }, finalSettle),
                   yTest, 1.0e-10);

    // Leap-day edge: settlement on 2024-02-29 maturing 2024-03-01 uses actual 1 / 365
    ChinaSSEFixedRateBond leapEdgeBond(0, 100.0,
                                       Date(1, September, 2022), Date(1, March, 2024),
                                       Semiannual, 0.03);
    Date leapDay(29, February, 2024);
    Real expectedLeapDirty = 101.5 / (1.0 + yTest * 1.0 / 365.0);
    QL_CHECK_CLOSE(leapEdgeBond.chinaDirtyPrice(yTest, leapDay), expectedLeapDirty, 1.0e-10);
    QL_CHECK_CLOSE(leapEdgeBond.chinaYield({ expectedLeapDirty, Bond::Price::Dirty }, leapDay),
                   yTest, 1.0e-10);

    // 8-decimal rounding option for SSE accrued interest
    ChinaSSEFixedRateBond round8Bond(1, 100.0, start, maturity, Semiannual, 0.04,
                                     Calendar(), DayCounter(), DayCounter(),
                                     Following, 100.0, Date(), ClosestRounding(8));
    QL_CHECK_CLOSE(round8Bond.accruedAmount(sat),
                   ClosestRounding(8)(sseBond.accruedAmount(sat)), 1.0e-12);

    // Analytical risk measures vs central finite differences (multi-period & final period)
    Real eps = 1.0e-6;
    Real epsConv = 1.0e-4;
    for (const auto& pair : std::vector<std::pair<const ChinaSSEFixedRateBond*, Date>>{
             { &sseBond, sat }, { &finalBond, finalSettle } }) {
        const ChinaSSEFixedRateBond& b = *pair.first;
        const Date& s = pair.second;
        Real p0 = b.chinaDirtyPrice(yTest, s);
        Real pUp = b.chinaDirtyPrice(yTest + eps, s);
        Real pDn = b.chinaDirtyPrice(yTest - eps, s);
        Real pUpC = b.chinaDirtyPrice(yTest + epsConv, s);
        Real pDnC = b.chinaDirtyPrice(yTest - epsConv, s);
        Real fdModDur = -(pUp - pDn) / (2.0 * eps * p0);
        Real fdConv = (pUpC - 2.0 * p0 + pDnC) / (epsConv * epsConv * p0);
        Real fdBpv = b.chinaDirtyPrice(yTest + 0.0001, s) - p0;

        QL_CHECK_CLOSE(b.chinaDuration(yTest, Duration::Modified, s), fdModDur, 1.0e-5);
        QL_CHECK_CLOSE(b.chinaConvexity(yTest, s), fdConv, 1.0e-4);
        QL_CHECK_CLOSE(b.chinaBasisPointValue(yTest, s), fdBpv, 1.0e-5);

        Real yvbp = ChinaBondFunctions::yieldValueBasisPoint(b, yTest, s, b.chinaConventions());
        Real expectedYvbp = -0.01 / (fdModDur * p0);
        QL_CHECK_CLOSE(yvbp, expectedYvbp, 1.0e-5);
    }

    // Isolated external calendar overrides SSE coupon payment date without mutating global SSE
    std::istringstream iss("date,type\n2026-03-16,holiday\n");
    Calendar customSse = China::fromStream(China::SSE, iss);
    ChinaSSEFixedRateBond customCalBond(1, 100.0,
                                        Date(16, March, 2025), Date(16, March, 2028),
                                        Annual, 0.025, customSse);
    BOOST_CHECK_EQUAL(customCalBond.cashflows()[0]->date(), Date(17, March, 2026));
    BOOST_CHECK(China(China::SSE).isBusinessDay(Date(16, March, 2026)));
}

BOOST_AUTO_TEST_CASE(testChinaSSEDiscountBond) {
    BOOST_TEST_MESSAGE("Testing ChinaSSEDiscountBond pricing, accrual modes, and sensitivities...");

    Date start(10, January, 2025);
    Date maturity(11, July, 2025);
    Date settle(11, April, 2025);
    Settings::instance().evaluationDate() = settle;

    ChinaSSEDiscountBond discWithIssue(0, 100.0, start, maturity, 99.0);
    ChinaSSEDiscountBond discZero(0, 100.0, start, maturity);

    BOOST_CHECK_EQUAL(discWithIssue.market(), China::SSE);
    BOOST_CHECK_EQUAL(discZero.market(), China::SSE);

    Rate y = 0.02;
    Real expectedDirty = 100.0 / (1.0 + y * 91.0 / 365.0);
    Real expectedAI = (100.0 - 99.0) * 91.0 / 182.0;

    QL_CHECK_CLOSE(discWithIssue.accruedAmount(settle), expectedAI, 1.0e-10);
    QL_CHECK_SMALL(discZero.accruedAmount(settle), 1.0e-12);
    QL_CHECK_CLOSE(discWithIssue.chinaDirtyPrice(y, settle), expectedDirty, 1.0e-10);
    QL_CHECK_CLOSE(discWithIssue.chinaCleanPrice(y, settle), expectedDirty - expectedAI, 1.0e-10);
    QL_CHECK_CLOSE(discZero.chinaCleanPrice(y, settle), expectedDirty, 1.0e-10);
    QL_CHECK_CLOSE(
        discWithIssue.chinaYield({ expectedDirty - expectedAI, Bond::Price::Clean }, settle),
        y, 1.0e-10);

    // Friday trade consistency (Fri 2025-04-11 -> default accrual/valuation Sat 2025-04-12)
    Real friDirty = discWithIssue.chinaDirtyPrice(y);
    Real friClean = discWithIssue.chinaCleanPrice(y);
    QL_CHECK_CLOSE(friDirty - friClean, discWithIssue.accruedAmount(), 1.0e-10);
    QL_CHECK_CLOSE(friDirty, discWithIssue.chinaDirtyPrice(y, Date(12, April, 2025)), 1.0e-12);

    // > 1Y discount bond uses annual compounding with Actual/365 (Fixed)
    Date longMaturity(10, January, 2027);
    ChinaSSEDiscountBond longDisc(0, 100.0, start, longMaturity, 96.0);
    Real T = Actual365Fixed(Actual365Fixed::Standard).yearFraction(settle, longMaturity);
    BOOST_CHECK(T > 1.0);
    Real expectedLongDirty = 100.0 / std::pow(1.0 + y, T);
    QL_CHECK_CLOSE(longDisc.chinaDirtyPrice(y, settle), expectedLongDirty, 1.0e-10);
    QL_CHECK_CLOSE(longDisc.chinaYield({ expectedLongDirty, Bond::Price::Dirty }, settle),
                   y, 1.0e-10);

    // Finite-difference duration and convexity on both <=1Y and >1Y
    Real eps = 1.0e-6;
    Real epsConv = 1.0e-4;
    for (const ChinaSSEDiscountBond* bp : { &discWithIssue, &longDisc }) {
        Real p0 = bp->chinaDirtyPrice(y, settle);
        Real pUp = bp->chinaDirtyPrice(y + eps, settle);
        Real pDn = bp->chinaDirtyPrice(y - eps, settle);
        Real pUpC = bp->chinaDirtyPrice(y + epsConv, settle);
        Real pDnC = bp->chinaDirtyPrice(y - epsConv, settle);
        Real fdModDur = -(pUp - pDn) / (2.0 * eps * p0);
        Real fdConv = (pUpC - 2.0 * p0 + pDnC) / (epsConv * epsConv * p0);
        QL_CHECK_CLOSE(bp->chinaDuration(y, Duration::Modified, settle), fdModDur, 1.0e-5);
        QL_CHECK_CLOSE(bp->chinaConvexity(y, settle), fdConv, 1.0e-4);
    }
}

BOOST_AUTO_TEST_CASE(testChinaSSEBulletBond) {
    BOOST_TEST_MESSAGE("Testing ChinaSSEBulletBond pricing, leap-day accrual, and regime shift...");

    Date start(15, May, 2023);
    Date maturity(15, May, 2026);
    Rate coupon = 0.03;

    ChinaSSEBulletBond bullet(0, 100.0, start, maturity, coupon);
    BOOST_CHECK_EQUAL(bullet.market(), China::SSE);

    // Exact 3 years skipping Feb 29, 2024 => coupon = 9.0, FV = 109.0
    QL_CHECK_CLOSE(bullet.cashflows()[0]->amount(), 9.0, 1.0e-10);

    // Trade dates 2024-02-28 and 2024-02-29 give identical accrued; 2024-03-01 advances 1 day
    Settings::instance().evaluationDate() = Date(28, February, 2024);
    QL_CHECK_CLOSE(bullet.accruedAmount(), Real(100.0 * coupon * 290.0 / 365.0), 1.0e-10);
    Settings::instance().evaluationDate() = Date(29, February, 2024);
    QL_CHECK_CLOSE(bullet.accruedAmount(), Real(100.0 * coupon * 290.0 / 365.0), 1.0e-10);
    Settings::instance().evaluationDate() = Date(1, March, 2024);
    QL_CHECK_CLOSE(bullet.accruedAmount(), Real(100.0 * coupon * 291.0 / 365.0), 1.0e-10);

    // > 1Y remaining: annual compounding with Actual/365 (Fixed)
    Date sLong(15, August, 2024);
    Real TLong = Actual365Fixed(Actual365Fixed::Standard).yearFraction(sLong, maturity);
    BOOST_CHECK(TLong > 1.0);
    Rate y = 0.026;
    Real expectedLongDirty = 109.0 / std::pow(1.0 + y, TLong);
    QL_CHECK_CLOSE(bullet.chinaDirtyPrice(y, sLong), expectedLongDirty, 1.0e-10);
    QL_CHECK_CLOSE(bullet.chinaYield({ expectedLongDirty, Bond::Price::Dirty }, sLong),
                   y, 1.0e-10);

    // <= 1Y remaining: simple interest with Actual/365 (Fixed)
    Date sShort(15, November, 2025);
    Real TShort = Actual365Fixed(Actual365Fixed::Standard).yearFraction(sShort, maturity);
    BOOST_CHECK(TShort <= 1.0);
    Real expectedShortDirty = 109.0 / (1.0 + y * TShort);
    QL_CHECK_CLOSE(bullet.chinaDirtyPrice(y, sShort), expectedShortDirty, 1.0e-10);
    QL_CHECK_CLOSE(bullet.chinaYield({ expectedShortDirty, Bond::Price::Dirty }, sShort),
                   y, 1.0e-10);

    // Friday trade consistency (Fri 2025-10-17 -> Sat 2025-10-18)
    Settings::instance().evaluationDate() = Date(17, October, 2025);
    Real friDirty = bullet.chinaDirtyPrice(y);
    Real friClean = bullet.chinaCleanPrice(y);
    QL_CHECK_CLOSE(friDirty - friClean, bullet.accruedAmount(), 1.0e-10);
    QL_CHECK_CLOSE(friDirty, bullet.chinaDirtyPrice(y, Date(18, October, 2025)), 1.0e-12);
}

BOOST_AUTO_TEST_CASE(testChinaSSEFloatingRateBond) {
    BOOST_TEST_MESSAGE("Testing ChinaSSEFloatingRateBond discount margin, risk, and observability...");

    Date today(17, October, 2025); // Friday
    Settings::instance().evaluationDate() = today;

    auto rateQuote = ext::make_shared<SimpleQuote>(0.02);
    Handle<YieldTermStructure> curve(flatRate(today, rateQuote, Actual365Fixed()));
    auto fwdShibor = ext::make_shared<Shibor>(Period(3, Months), curve);
    fwdShibor->addFixing(fwdShibor->fixingDate(Date(28, August, 2025)), 0.019);

    ChinaSSEFloatingRateBond frn(1, 100.0,
                                 Date(28, February, 2025), Date(28, February, 2028),
                                 Quarterly, fwdShibor, 0.0040, 1.0);
    auto engine = ext::make_shared<DiscountingBondEngine>(curve);
    frn.setPricingEngine(engine);

    BOOST_CHECK_EQUAL(frn.market(), China::SSE);
    // Coupon theoretically on working-weekend Sat 2026-02-28 rolls Following to Mon 2026-03-02
    BOOST_CHECK_EQUAL(frn.cashflows()[3]->date(), Date(2, March, 2026));

    // Friday trade consistency: default valuation/accrual date is Sat Oct 18, 2025
    Rate refRate = 0.0185;
    Spread dm = 0.0035;
    Real cleanP = frn.chinaCleanPrice(dm, refRate);
    Real dirtyP = frn.chinaDirtyPrice(dm, refRate);
    QL_CHECK_CLOSE(dirtyP - cleanP, frn.accruedAmount(), 1.0e-10);
    QL_CHECK_CLOSE(dirtyP, frn.chinaDirtyPrice(dm, refRate, Date(18, October, 2025)), 1.0e-12);
    QL_CHECK_CLOSE(frn.discountMargin({ cleanP, Bond::Price::Clean }, refRate), dm, 1.0e-9);
    QL_CHECK_CLOSE(frn.discountMargin({ dirtyP, Bond::Price::Dirty }, refRate), dm, 1.0e-9);

    // Spread duration, convexity, and BPV vs central finite differences
    Real eps = 1.0e-6;
    Real epsConv = 1.0e-4;
    Real pUp = frn.chinaDirtyPrice(dm + eps, refRate);
    Real pDn = frn.chinaDirtyPrice(dm - eps, refRate);
    Real pUpC = frn.chinaDirtyPrice(dm + epsConv, refRate);
    Real pDnC = frn.chinaDirtyPrice(dm - epsConv, refRate);
    Real fdSpreadDur = -(pUp - pDn) / (2.0 * eps * dirtyP);
    Real fdSpreadConv = (pUpC - 2.0 * dirtyP + pDnC) / (epsConv * epsConv * dirtyP);
    Real fdSpreadBpv = frn.chinaDirtyPrice(dm + 0.0001, refRate) - dirtyP;

    QL_CHECK_CLOSE(frn.spreadDuration(dm, refRate), fdSpreadDur, 1.0e-5);
    QL_CHECK_CLOSE(frn.spreadConvexity(dm, refRate), fdSpreadConv, 1.0e-4);
    QL_CHECK_CLOSE(frn.spreadBasisPointValue(dm, refRate), fdSpreadBpv, 1.0e-5);

    // Observability: moving discount curve quote moves NPV; moving evaluationDate moves cleanPrice
    Real npv1 = frn.NPV();
    rateQuote->setValue(0.03);
    BOOST_CHECK(frn.NPV() != npv1);

    Real cleanBefore = frn.cleanPrice();
    Settings::instance().evaluationDate() = Date(24, October, 2025);
    BOOST_CHECK(frn.cleanPrice() != cleanBefore);

    // Final coupon period FRN discount margin round-trip
    Date finalFrnSettle(15, January, 2028);
    Settings::instance().evaluationDate() = finalFrnSettle;
    fwdShibor->addFixing(fwdShibor->fixingDate(Date(28, November, 2027)), 0.021);
    Real finalDirty = frn.chinaDirtyPrice(dm, refRate, finalFrnSettle);
    QL_CHECK_CLOSE(frn.discountMargin({ finalDirty, Bond::Price::Dirty }, refRate, finalFrnSettle),
                   dm, 1.0e-9);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()
