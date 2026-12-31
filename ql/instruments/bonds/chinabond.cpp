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

#include <ql/instruments/bonds/chinabond.hpp>
#include <ql/cashflows/fixedratecoupon.hpp>
#include <ql/time/calendars/nullcalendar.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>
#include <ql/time/schedule.hpp>
#include <utility>

namespace QuantLib {

    namespace {

        Calendar resolveChinaCalendar(China::Market market, const Calendar& calendar) {
            return calendar.empty() ? Calendar(China(market)) : calendar;
        }

        ChinaBondFunctions::Conventions makeChinaConventions(
            China::Market market,
            Frequency freq,
            const DayCounter& accrualDayCounter,
            const DayCounter& singlePeriodDayCounter,
            const Rounding& accruedRounding,
            bool useTheoreticalDates) {
            ChinaBondFunctions::Conventions conv =
                (market == China::SSE)
                    ? ChinaBondFunctions::Conventions::exchange(
                          freq, useTheoreticalDates, accruedRounding)
                    : ChinaBondFunctions::Conventions::interbank(
                          freq, useTheoreticalDates, accruedRounding);

            if (!accrualDayCounter.empty()) {
                conv.accruedDayCounter = accrualDayCounter;
                if (market == China::IB)
                    conv.couponDayCounter = accrualDayCounter;
            }
            if (!singlePeriodDayCounter.empty())
                conv.singlePeriodDayCounter = singlePeriodDayCounter;

            return conv;
        }

    }

    // ChinaFixedRateBond

    ChinaFixedRateBond::ChinaFixedRateBond(Natural settlementDays,
                                           Real faceAmount,
                                           const Date& startDate,
                                           const Date& maturityDate,
                                           Frequency frequency,
                                           Rate couponRate,
                                           China::Market market,
                                           const Calendar& calendar,
                                           const DayCounter& accrualDayCounter,
                                           const DayCounter& singlePeriodDayCounter,
                                           BusinessDayConvention paymentConvention,
                                           Real redemption,
                                           const Date& issueDate,
                                           const Rounding& accruedRounding,
                                           bool useTheoreticalDates)
    : FixedRateBond(settlementDays,
                    faceAmount,
                    Schedule(startDate, maturityDate, Period(frequency),
                             NullCalendar(), Unadjusted, Unadjusted,
                             DateGeneration::Backward, false),
                    std::vector<Rate>(1, couponRate),
                    makeChinaConventions(market, frequency, accrualDayCounter,
                                         singlePeriodDayCounter, accruedRounding,
                                         useTheoreticalDates).couponDayCounter,
                    paymentConvention,
                    redemption,
                    issueDate == Date() ? startDate : issueDate,
                    resolveChinaCalendar(market, calendar)),
      market_(market),
      conventions_(makeChinaConventions(market, frequency, accrualDayCounter,
                                        singlePeriodDayCounter, accruedRounding,
                                        useTheoreticalDates)) {}

    ChinaFixedRateBond::ChinaFixedRateBond(Natural settlementDays,
                                           Real faceAmount,
                                           Schedule schedule,
                                           const std::vector<Rate>& coupons,
                                           China::Market market,
                                           const Calendar& calendar,
                                           const DayCounter& accrualDayCounter,
                                           const DayCounter& singlePeriodDayCounter,
                                           BusinessDayConvention paymentConvention,
                                           Real redemption,
                                           const Date& issueDate,
                                           const Rounding& accruedRounding,
                                           bool useTheoreticalDates)
    : FixedRateBond(settlementDays,
                    faceAmount,
                    schedule,
                    coupons,
                    makeChinaConventions(
                        market,
                        schedule.hasTenor() ? schedule.tenor().frequency() : NoFrequency,
                        accrualDayCounter, singlePeriodDayCounter, accruedRounding,
                        useTheoreticalDates).couponDayCounter,
                    paymentConvention,
                    redemption,
                    issueDate,
                    resolveChinaCalendar(market, calendar)),
      market_(market),
      conventions_(makeChinaConventions(
          market,
          schedule.hasTenor() ? schedule.tenor().frequency() : NoFrequency,
          accrualDayCounter, singlePeriodDayCounter, accruedRounding,
          useTheoreticalDates)) {}

    Real ChinaFixedRateBond::accruedAmount(Date d) const {
        return ChinaBondFunctions::accruedAmount(*this, d, conventions_);
    }

    Real ChinaFixedRateBond::chinaCleanPrice(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::cleanPrice(*this, yield, settlementDate, conventions_);
    }

    Real ChinaFixedRateBond::chinaDirtyPrice(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::dirtyPrice(*this, yield, settlementDate, conventions_);
    }

    Rate ChinaFixedRateBond::chinaYield(Bond::Price price,
                                        Date settlementDate,
                                        Real accuracy,
                                        Size maxIterations,
                                        Rate guess) const {
        return ChinaBondFunctions::yield(*this, price, settlementDate, conventions_,
                                         accuracy, maxIterations, guess);
    }

    Time ChinaFixedRateBond::chinaDuration(Rate yield,
                                           Duration::Type type,
                                           Date settlementDate) const {
        return ChinaBondFunctions::duration(*this, yield, type, settlementDate, conventions_);
    }

    Real ChinaFixedRateBond::chinaConvexity(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::convexity(*this, yield, settlementDate, conventions_);
    }

    Real ChinaFixedRateBond::chinaBasisPointValue(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::basisPointValue(*this, yield, settlementDate, conventions_);
    }

    // ChinaDiscountBond

    ChinaDiscountBond::ChinaDiscountBond(Natural settlementDays,
                                         Real faceAmount,
                                         const Date& startDate,
                                         const Date& maturityDate,
                                         Real issuePrice,
                                         China::Market market,
                                         const Calendar& calendar,
                                         const DayCounter& yieldDayCounter,
                                         BusinessDayConvention paymentConvention,
                                         Real redemption,
                                         const Date& issueDate,
                                         const Rounding& accruedRounding,
                                         bool useTheoreticalDates)
    : ZeroCouponBond(settlementDays,
                     resolveChinaCalendar(market, calendar),
                     faceAmount,
                     maturityDate,
                     paymentConvention,
                     redemption,
                     issueDate == Date() ? startDate : issueDate),
      startDate_(startDate),
      issuePrice_(issuePrice),
      redemption_(redemption),
      market_(market),
      conventions_(makeChinaConventions(market, Annual, DayCounter(),
                                        yieldDayCounter, accruedRounding,
                                        useTheoreticalDates)) {
        QL_REQUIRE(startDate_ < maturityDate,
                   "start date (" << startDate_ << ") must precede maturity date ("
                                  << maturityDate << ")");
    }

    Real ChinaDiscountBond::accruedAmount(Date d) const {
        if (issuePrice_ == Null<Real>())
            return 0.0;
        if (d == Date())
            d = ChinaBondFunctions::defaultAccrualDate(*this, market_);
        if (d <= startDate_ || d >= maturityDate_)
            return 0.0;
        Real totalDays = Real(maturityDate_ - startDate_);
        Real elapsedDays = Real(d - startDate_);
        Real result = (redemption_ - issuePrice_) * elapsedDays / totalDays;
        return conventions_.accruedRounding(result);
    }

    Real ChinaDiscountBond::chinaCleanPrice(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::cleanPrice(*this, yield, settlementDate, conventions_);
    }

    Real ChinaDiscountBond::chinaDirtyPrice(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::dirtyPrice(*this, yield, settlementDate, conventions_);
    }

    Rate ChinaDiscountBond::chinaYield(Bond::Price price,
                                       Date settlementDate,
                                       Real accuracy,
                                       Size maxIterations,
                                       Rate guess) const {
        return ChinaBondFunctions::yield(*this, price, settlementDate, conventions_,
                                         accuracy, maxIterations, guess);
    }

    Time ChinaDiscountBond::chinaDuration(Rate yield,
                                          Duration::Type type,
                                          Date settlementDate) const {
        return ChinaBondFunctions::duration(*this, yield, type, settlementDate, conventions_);
    }

    Real ChinaDiscountBond::chinaConvexity(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::convexity(*this, yield, settlementDate, conventions_);
    }

    Real ChinaDiscountBond::chinaBasisPointValue(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::basisPointValue(*this, yield, settlementDate, conventions_);
    }

    // ChinaBulletBond

    ChinaBulletBond::ChinaBulletBond(Natural settlementDays,
                                     Real faceAmount,
                                     const Date& startDate,
                                     const Date& maturityDate,
                                     Rate couponRate,
                                     China::Market market,
                                     const Calendar& calendar,
                                     const DayCounter& accrualDayCounter,
                                     BusinessDayConvention paymentConvention,
                                     Real redemption,
                                     const Date& issueDate,
                                     const Rounding& accruedRounding,
                                     bool useTheoreticalDates)
    : Bond(settlementDays,
           resolveChinaCalendar(market, calendar),
           issueDate == Date() ? startDate : issueDate),
      couponRate_(couponRate),
      market_(market) {
        QL_REQUIRE(startDate < maturityDate,
                   "start date (" << startDate << ") must precede maturity date ("
                                  << maturityDate << ")");

        DayCounter defaultDc =
            (market == China::SSE) ? DayCounter(Actual365Fixed(Actual365Fixed::ChinaExchange))
                                   : DayCounter(ActualActual(ActualActual::ChinaBond));
        DayCounter dc = accrualDayCounter.empty() ? defaultDc : accrualDayCounter;

        conventions_ = (market == China::SSE)
                           ? ChinaBondFunctions::Conventions::exchange(
                                 Annual, useTheoreticalDates, accruedRounding)
                           : ChinaBondFunctions::Conventions::interbank(
                                 Annual, useTheoreticalDates, accruedRounding);
        conventions_.couponDayCounter = dc;
        conventions_.accruedDayCounter = dc;
        conventions_.singlePeriodDayCounter =
            (accrualDayCounter.empty() && market == China::SSE)
                ? DayCounter(Actual365Fixed(Actual365Fixed::Standard))
                : dc;

        maturityDate_ = maturityDate;
        Date paymentDate = calendar_.adjust(maturityDate, paymentConvention);
        cashflows_.push_back(ext::make_shared<FixedRateCoupon>(
            paymentDate, faceAmount, couponRate, dc,
            startDate, maturityDate, startDate, maturityDate));
        addRedemptionsToCashflows(std::vector<Real>(1, redemption));

        for (const auto& cf : cashflows_)
            registerWith(cf);

        QL_ENSURE(!cashflows().empty(), "bullet bond with no cashflows!");
        QL_ENSURE(redemptions_.size() == 1, "multiple redemptions created");
    }

    Real ChinaBulletBond::accruedAmount(Date d) const {
        return ChinaBondFunctions::accruedAmount(*this, d, conventions_);
    }

    Real ChinaBulletBond::chinaCleanPrice(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::cleanPrice(*this, yield, settlementDate, conventions_);
    }

    Real ChinaBulletBond::chinaDirtyPrice(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::dirtyPrice(*this, yield, settlementDate, conventions_);
    }

    Rate ChinaBulletBond::chinaYield(Bond::Price price,
                                     Date settlementDate,
                                     Real accuracy,
                                     Size maxIterations,
                                     Rate guess) const {
        return ChinaBondFunctions::yield(*this, price, settlementDate, conventions_,
                                         accuracy, maxIterations, guess);
    }

    Time ChinaBulletBond::chinaDuration(Rate yield,
                                        Duration::Type type,
                                        Date settlementDate) const {
        return ChinaBondFunctions::duration(*this, yield, type, settlementDate, conventions_);
    }

    Real ChinaBulletBond::chinaConvexity(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::convexity(*this, yield, settlementDate, conventions_);
    }

    Real ChinaBulletBond::chinaBasisPointValue(Rate yield, Date settlementDate) const {
        return ChinaBondFunctions::basisPointValue(*this, yield, settlementDate, conventions_);
    }

    // ChinaFloatingRateBond

    ChinaFloatingRateBond::ChinaFloatingRateBond(Natural settlementDays,
                                                 Real faceAmount,
                                                 const Date& startDate,
                                                 const Date& maturityDate,
                                                 Frequency frequency,
                                                 const ext::shared_ptr<IborIndex>& iborIndex,
                                                 Spread spread,
                                                 Real gearing,
                                                 China::Market market,
                                                 const Calendar& calendar,
                                                 const DayCounter& accrualDayCounter,
                                                 const DayCounter& singlePeriodDayCounter,
                                                 BusinessDayConvention paymentConvention,
                                                 Natural fixingDays,
                                                 Real redemption,
                                                 const Date& issueDate,
                                                 const Rounding& accruedRounding,
                                                 bool useTheoreticalDates)
    : FloatingRateBond(settlementDays,
                       faceAmount,
                       Schedule(startDate, maturityDate, Period(frequency),
                                resolveChinaCalendar(market, calendar),
                                Unadjusted, Unadjusted,
                                DateGeneration::Backward, false),
                       iborIndex,
                       makeChinaConventions(market, frequency, accrualDayCounter,
                                            singlePeriodDayCounter, accruedRounding,
                                            useTheoreticalDates).couponDayCounter,
                       paymentConvention,
                       fixingDays,
                       std::vector<Real>(1, gearing),
                       std::vector<Spread>(1, spread),
                       {},
                       {},
                       false,
                       redemption,
                       issueDate == Date() ? startDate : issueDate),
      market_(market),
      conventions_(makeChinaConventions(market, frequency, accrualDayCounter,
                                        singlePeriodDayCounter, accruedRounding,
                                        useTheoreticalDates)) {}

    ChinaFloatingRateBond::ChinaFloatingRateBond(Natural settlementDays,
                                                 Real faceAmount,
                                                 Schedule schedule,
                                                 const ext::shared_ptr<IborIndex>& iborIndex,
                                                 const std::vector<Real>& gearings,
                                                 const std::vector<Spread>& spreads,
                                                 const std::vector<Rate>& caps,
                                                 const std::vector<Rate>& floors,
                                                 China::Market market,
                                                 const DayCounter& accrualDayCounter,
                                                 const DayCounter& singlePeriodDayCounter,
                                                 BusinessDayConvention paymentConvention,
                                                 Natural fixingDays,
                                                 Real redemption,
                                                 const Date& issueDate,
                                                 const Rounding& accruedRounding,
                                                 bool useTheoreticalDates)
    : FloatingRateBond(settlementDays,
                       faceAmount,
                       schedule,
                       iborIndex,
                       makeChinaConventions(
                           market,
                           schedule.hasTenor() ? schedule.tenor().frequency() : NoFrequency,
                           accrualDayCounter, singlePeriodDayCounter, accruedRounding,
                           useTheoreticalDates).couponDayCounter,
                       paymentConvention,
                       fixingDays,
                       gearings,
                       spreads,
                       caps,
                       floors,
                       false,
                       redemption,
                       issueDate),
      market_(market),
      conventions_(makeChinaConventions(
          market,
          schedule.hasTenor() ? schedule.tenor().frequency() : NoFrequency,
          accrualDayCounter, singlePeriodDayCounter, accruedRounding,
          useTheoreticalDates)) {}

    Real ChinaFloatingRateBond::accruedAmount(Date d) const {
        return ChinaBondFunctions::accruedAmount(*this, d, conventions_);
    }

    Real ChinaFloatingRateBond::chinaCleanPrice(Spread discountMargin,
                                                Rate referenceRate,
                                                Date settlementDate) const {
        return ChinaBondFunctions::cleanPrice(*this, discountMargin, referenceRate,
                                              settlementDate, conventions_);
    }

    Real ChinaFloatingRateBond::chinaDirtyPrice(Spread discountMargin,
                                                Rate referenceRate,
                                                Date settlementDate) const {
        return ChinaBondFunctions::dirtyPrice(*this, discountMargin, referenceRate,
                                              settlementDate, conventions_);
    }

    Spread ChinaFloatingRateBond::discountMargin(Bond::Price price,
                                                 Rate referenceRate,
                                                 Date settlementDate,
                                                 Real accuracy,
                                                 Size maxIterations,
                                                 Spread guess) const {
        return ChinaBondFunctions::discountMargin(*this, price, referenceRate, settlementDate,
                                                  conventions_, accuracy, maxIterations, guess);
    }

    Time ChinaFloatingRateBond::spreadDuration(Spread discountMargin,
                                               Rate referenceRate,
                                               Date settlementDate) const {
        return ChinaBondFunctions::spreadDuration(*this, discountMargin, referenceRate,
                                                  settlementDate, conventions_);
    }

    Real ChinaFloatingRateBond::spreadConvexity(Spread discountMargin,
                                                Rate referenceRate,
                                                Date settlementDate) const {
        return ChinaBondFunctions::spreadConvexity(*this, discountMargin, referenceRate,
                                                   settlementDate, conventions_);
    }

    Real ChinaFloatingRateBond::spreadBasisPointValue(Spread discountMargin,
                                                      Rate referenceRate,
                                                      Date settlementDate) const {
        return ChinaBondFunctions::spreadBasisPointValue(*this, discountMargin, referenceRate,
                                                         settlementDate, conventions_);
    }

    Rate ChinaFloatingRateBond::chinaYield(Bond::Price price,
                                           Date settlementDate,
                                           Real accuracy,
                                           Size maxIterations,
                                           Rate guess) const {
        return ChinaBondFunctions::yield(*this, price, settlementDate, conventions_,
                                         accuracy, maxIterations, guess);
    }

    // ChinaSSEFixedRateBond

    ChinaSSEFixedRateBond::ChinaSSEFixedRateBond(Natural settlementDays,
                                                 Real faceAmount,
                                                 const Date& startDate,
                                                 const Date& maturityDate,
                                                 Frequency frequency,
                                                 Rate couponRate,
                                                 const Calendar& calendar,
                                                 const DayCounter& accrualDayCounter,
                                                 const DayCounter& singlePeriodDayCounter,
                                                 BusinessDayConvention paymentConvention,
                                                 Real redemption,
                                                 const Date& issueDate,
                                                 const Rounding& accruedRounding,
                                                 bool useTheoreticalDates)
    : ChinaFixedRateBond(settlementDays,
                         faceAmount,
                         startDate,
                         maturityDate,
                         frequency,
                         couponRate,
                         China::SSE,
                         calendar,
                         accrualDayCounter,
                         singlePeriodDayCounter,
                         paymentConvention,
                         redemption,
                         issueDate,
                         accruedRounding,
                         useTheoreticalDates) {}

    ChinaSSEFixedRateBond::ChinaSSEFixedRateBond(Natural settlementDays,
                                                 Real faceAmount,
                                                 Schedule schedule,
                                                 const std::vector<Rate>& coupons,
                                                 const Calendar& calendar,
                                                 const DayCounter& accrualDayCounter,
                                                 const DayCounter& singlePeriodDayCounter,
                                                 BusinessDayConvention paymentConvention,
                                                 Real redemption,
                                                 const Date& issueDate,
                                                 const Rounding& accruedRounding,
                                                 bool useTheoreticalDates)
    : ChinaFixedRateBond(settlementDays,
                         faceAmount,
                         std::move(schedule),
                         coupons,
                         China::SSE,
                         calendar,
                         accrualDayCounter,
                         singlePeriodDayCounter,
                         paymentConvention,
                         redemption,
                         issueDate,
                         accruedRounding,
                         useTheoreticalDates) {}

    // ChinaSSEDiscountBond

    ChinaSSEDiscountBond::ChinaSSEDiscountBond(Natural settlementDays,
                                               Real faceAmount,
                                               const Date& startDate,
                                               const Date& maturityDate,
                                               Real issuePrice,
                                               const Calendar& calendar,
                                               const DayCounter& yieldDayCounter,
                                               BusinessDayConvention paymentConvention,
                                               Real redemption,
                                               const Date& issueDate,
                                               const Rounding& accruedRounding,
                                               bool useTheoreticalDates)
    : ChinaDiscountBond(settlementDays,
                        faceAmount,
                        startDate,
                        maturityDate,
                        issuePrice,
                        China::SSE,
                        calendar,
                        yieldDayCounter,
                        paymentConvention,
                        redemption,
                        issueDate,
                        accruedRounding,
                        useTheoreticalDates) {}

    // ChinaSSEBulletBond

    ChinaSSEBulletBond::ChinaSSEBulletBond(Natural settlementDays,
                                           Real faceAmount,
                                           const Date& startDate,
                                           const Date& maturityDate,
                                           Rate couponRate,
                                           const Calendar& calendar,
                                           const DayCounter& accrualDayCounter,
                                           BusinessDayConvention paymentConvention,
                                           Real redemption,
                                           const Date& issueDate,
                                           const Rounding& accruedRounding,
                                           bool useTheoreticalDates)
    : ChinaBulletBond(settlementDays,
                      faceAmount,
                      startDate,
                      maturityDate,
                      couponRate,
                      China::SSE,
                      calendar,
                      accrualDayCounter,
                      paymentConvention,
                      redemption,
                      issueDate,
                      accruedRounding,
                      useTheoreticalDates) {}

    // ChinaSSEFloatingRateBond

    ChinaSSEFloatingRateBond::ChinaSSEFloatingRateBond(Natural settlementDays,
                                                       Real faceAmount,
                                                       const Date& startDate,
                                                       const Date& maturityDate,
                                                       Frequency frequency,
                                                       const ext::shared_ptr<IborIndex>& iborIndex,
                                                       Spread spread,
                                                       Real gearing,
                                                       const Calendar& calendar,
                                                       const DayCounter& accrualDayCounter,
                                                       const DayCounter& singlePeriodDayCounter,
                                                       BusinessDayConvention paymentConvention,
                                                       Natural fixingDays,
                                                       Real redemption,
                                                       const Date& issueDate,
                                                       const Rounding& accruedRounding,
                                                       bool useTheoreticalDates)
    : ChinaFloatingRateBond(settlementDays,
                            faceAmount,
                            startDate,
                            maturityDate,
                            frequency,
                            iborIndex,
                            spread,
                            gearing,
                            China::SSE,
                            calendar,
                            accrualDayCounter,
                            singlePeriodDayCounter,
                            paymentConvention,
                            fixingDays,
                            redemption,
                            issueDate,
                            accruedRounding,
                            useTheoreticalDates) {}

    ChinaSSEFloatingRateBond::ChinaSSEFloatingRateBond(Natural settlementDays,
                                                       Real faceAmount,
                                                       Schedule schedule,
                                                       const ext::shared_ptr<IborIndex>& iborIndex,
                                                       const std::vector<Real>& gearings,
                                                       const std::vector<Spread>& spreads,
                                                       const std::vector<Rate>& caps,
                                                       const std::vector<Rate>& floors,
                                                       const DayCounter& accrualDayCounter,
                                                       const DayCounter& singlePeriodDayCounter,
                                                       BusinessDayConvention paymentConvention,
                                                       Natural fixingDays,
                                                       Real redemption,
                                                       const Date& issueDate,
                                                       const Rounding& accruedRounding,
                                                       bool useTheoreticalDates)
    : ChinaFloatingRateBond(settlementDays,
                            faceAmount,
                            std::move(schedule),
                            iborIndex,
                            gearings,
                            spreads,
                            caps,
                            floors,
                            China::SSE,
                            accrualDayCounter,
                            singlePeriodDayCounter,
                            paymentConvention,
                            fixingDays,
                            redemption,
                            issueDate,
                            accruedRounding,
                            useTheoreticalDates) {}

}
