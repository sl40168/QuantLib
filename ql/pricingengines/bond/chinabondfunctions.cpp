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

#include <ql/pricingengines/bond/chinabondfunctions.hpp>
#include <ql/cashflows/capflooredcoupon.hpp>
#include <ql/cashflows/coupon.hpp>
#include <ql/cashflows/fixedratecoupon.hpp>
#include <ql/cashflows/floatingratecoupon.hpp>
#include <ql/instruments/bonds/fixedratebond.hpp>
#include <ql/math/solvers1d/newtonsafe.hpp>
#include <ql/pricingengines/bond/bondfunctions.hpp>
#include <ql/settings.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace QuantLib {

    namespace {

        struct GroupedFlow {
            Date effDate;
            Real amount = 0.0;
            Date accrualStart;
            Date refStart;
            Date refEnd;
            bool hasCoupon = false;
        };

        struct PreparedFlows {
            Date settlementDate;
            std::vector<GroupedFlow> flows;
            Size totalCoupons = 0;
        };

        struct EvalResult {
            Real npv = 0.0;
            Real d1 = 0.0;
            Real d2 = 0.0;
            Real weightedTime = 0.0;
            bool isSimple = false;
            Real freqUsed = 1.0;
        };

        Integer sign(Real x) {
            if (x == 0.0)
                return 0;
            return x > 0.0 ? 1 : -1;
        }

        Date resolveSettlement(const Bond& bond,
                               Date settlementDate,
                               const ChinaBondFunctions::Conventions& conventions) {
            return settlementDate == Date()
                       ? ChinaBondFunctions::defaultAccrualDate(bond, conventions.market)
                       : settlementDate;
        }

        bool legHasCoupons(const Leg& leg) {
            for (const auto& cf : leg) {
                if (coupon_cast(cf) != nullptr)
                    return true;
            }
            return false;
        }

        Real bondAccrued(const Bond& bond,
                         Date settlementDate,
                         const ChinaBondFunctions::Conventions& conventions) {
            if (!legHasCoupons(bond.cashflows()))
                return bond.accruedAmount(settlementDate);
            return ChinaBondFunctions::accruedAmount(bond, settlementDate, conventions);
        }

        PreparedFlows extractScheduleFlows(const Leg& leg,
                                           const Date& maturityDate,
                                           const Date& settlementDate,
                                           bool useTheoreticalDates) {
            PreparedFlows pf;
            pf.settlementDate = settlementDate;

            std::map<Date, Date> paymentToAccrualEnd;
            for (const auto& cf : leg) {
                auto cp = coupon_cast(cf);
                if (cp != nullptr) {
                    ++pf.totalCoupons;
                    paymentToAccrualEnd[cp->date()] = cp->accrualEndDate();
                }
            }

            std::map<Date, GroupedFlow> grouped;
            for (Size i = 0; i < leg.size(); ++i) {
                const auto& cf = leg[i];
                auto cp = coupon_cast(cf);
                Date effDate;
                if (useTheoreticalDates) {
                    if (cp != nullptr) {
                        effDate = cp->accrualEndDate();
                    } else {
                        auto it = paymentToAccrualEnd.find(cf->date());
                        if (it != paymentToAccrualEnd.end())
                            effDate = it->second;
                        else if (i + 1 == leg.size() && maturityDate != Date())
                            effDate = maturityDate;
                        else
                            effDate = cf->date();
                    }
                } else {
                    effDate = cf->date();
                }

                if (effDate <= settlementDate)
                    continue;

                Real amt = cf->tradingExCoupon(settlementDate) ? Real(0.0) : cf->amount();
                GroupedFlow& entry = grouped[effDate];
                entry.effDate = effDate;
                entry.amount += amt;
                if (cp != nullptr && !entry.hasCoupon) {
                    entry.hasCoupon = true;
                    entry.accrualStart = cp->accrualStartDate();
                    entry.refStart = cp->referencePeriodStart();
                    entry.refEnd = cp->referencePeriodEnd();
                }
            }

            pf.flows.reserve(grouped.size());
            for (auto& kv : grouped)
                pf.flows.push_back(std::move(kv.second));

            return pf;
        }

        Frequency inferFrequency(const Bond& bond,
                                 const Leg& leg,
                                 Frequency overrideFreq) {
            if (overrideFreq != NoFrequency && overrideFreq != Once)
                return overrideFreq;

            if (const auto* frb = dynamic_cast<const FixedRateBond*>(&bond)) {
                Frequency f = frb->frequency();
                if (f != NoFrequency && f != Once)
                    return f;
            }

            for (const auto& cf : leg) {
                auto cp = coupon_cast(cf);
                if (cp != nullptr && cp->referencePeriodEnd() > cp->referencePeriodStart()) {
                    Date::serial_type days = cp->referencePeriodEnd() - cp->referencePeriodStart();
                    auto months = static_cast<Integer>(std::lround(12.0 * double(days) / 365.0));
                    switch (months) {
                      case 12:
                        return Annual;
                      case 6:
                        return Semiannual;
                      case 4:
                        return EveryFourthMonth;
                      case 3:
                        return Quarterly;
                      case 2:
                        return Bimonthly;
                      case 1:
                        return Monthly;
                      default:
                        return Annual;
                    }
                }
            }
            return Annual;
        }

        EvalResult evaluateChinaFlows(const PreparedFlows& pf,
                                      Rate y,
                                      Frequency freq,
                                      const ChinaBondFunctions::Conventions& conv) {
            QL_REQUIRE(!pf.flows.empty(), "no remaining cash flows");

            EvalResult res;
            if (pf.flows.size() == 1) {
                const GroupedFlow& last = pf.flows[0];
                Real T = conv.singlePeriodDayCounter.yearFraction(pf.settlementDate, last.effDate);
                QL_REQUIRE(T > 0.0, "non-positive remaining time to maturity");

                Real fv = last.amount;
                bool useSimple = (pf.totalCoupons >= 2) || (T <= 1.0 + 1.0e-12);
                res.isSimple = useSimple;
                res.freqUsed = 1.0;

                if (useSimple) {
                    Real denom = 1.0 + y * T;
                    QL_REQUIRE(denom > 0.0,
                               "yield (" << y << ") leads to non-positive simple discount factor");
                    Real df = 1.0 / denom;
                    res.npv = fv * df;
                    res.d1 = -fv * T * df * df;
                    res.d2 = 2.0 * fv * T * T * df * df * df;
                    res.weightedTime = T * res.npv;
                } else {
                    Real q = 1.0 + y;
                    QL_REQUIRE(q > 0.0,
                               "yield (" << y << ") leads to non-positive compounding factor");
                    Real df = std::pow(q, -T);
                    res.npv = fv * df;
                    res.d1 = -fv * T * df / q;
                    res.d2 = fv * T * (T + 1.0) * df / (q * q);
                    res.weightedTime = T * res.npv;
                }
                return res;
            }

            Real f = Real(int(freq));
            QL_REQUIRE(f > 0.0, "invalid coupon frequency (" << freq << ")");
            Real q = 1.0 + y / f;
            QL_REQUIRE(q > 0.0,
                       "yield (" << y << ") leads to non-positive compounding factor");

            res.isSimple = false;
            res.freqUsed = f;

            Real e = 0.0;
            for (Size i = 0; i < pf.flows.size(); ++i) {
                const GroupedFlow& flow = pf.flows[i];
                Date dPrev = (i == 0) ? pf.settlementDate : pf.flows[i - 1].effDate;

                Real dt = 0.0;
                if (flow.hasCoupon) {
                    dt = conv.couponDayCounter.yearFraction(
                        dPrev, flow.effDate, flow.refStart, flow.refEnd);
                } else {
                    dt = conv.singlePeriodDayCounter.yearFraction(dPrev, flow.effDate);
                }
                e += f * dt;

                Real t = e / f;
                Real df = std::pow(q, -e);
                Real ddf = -t * df / q;
                Real d2df = t * (t + 1.0 / f) * df / (q * q);

                res.npv += flow.amount * df;
                res.d1 += flow.amount * ddf;
                res.d2 += flow.amount * d2df;
                res.weightedTime += t * flow.amount * df;
            }

            return res;
        }

        class ChinaIrrFinder {
          public:
            ChinaIrrFinder(const PreparedFlows& pf,
                           Real targetNpv,
                           Frequency freq,
                           const ChinaBondFunctions::Conventions& conv)
            : pf_(pf), targetNpv_(targetNpv), freq_(freq), conv_(conv) {
                checkSign();
            }

            Real operator()(Rate y) const {
                return evaluateChinaFlows(pf_, y, freq_, conv_).npv - targetNpv_;
            }

            Real derivative(Rate y) const {
                return evaluateChinaFlows(pf_, y, freq_, conv_).d1;
            }

          private:
            void checkSign() const {
                Integer lastSign = sign(Real(-targetNpv_));
                Integer signChanges = 0;
                for (const auto& flow : pf_.flows) {
                    Integer thisSign = sign(flow.amount);
                    if (lastSign * thisSign < 0)
                        ++signChanges;
                    if (thisSign != 0)
                        lastSign = thisSign;
                }
                QL_REQUIRE(signChanges > 0,
                           "the given cash flows cannot result in the given market "
                           "price due to their sign");
            }

            const PreparedFlows& pf_;
            Real targetNpv_;
            Frequency freq_;
            const ChinaBondFunctions::Conventions& conv_;
        };

        Rate solveChinaYield(const PreparedFlows& pf,
                             Real targetNpv,
                             Frequency freq,
                             const ChinaBondFunctions::Conventions& conv,
                             Real accuracy,
                             Size maxIterations,
                             Rate guess) {
            QL_REQUIRE(!pf.flows.empty(), "no remaining cash flows");
            QL_REQUIRE(targetNpv > 0.0, "positive dirty price required");

            if (pf.flows.size() == 1) {
                const GroupedFlow& last = pf.flows[0];
                Real T = conv.singlePeriodDayCounter.yearFraction(pf.settlementDate, last.effDate);
                QL_REQUIRE(T > 0.0, "non-positive remaining time to maturity");
                Real fv = last.amount;
                QL_REQUIRE(fv > 0.0, "positive final cash flow required");

                bool useSimple = (pf.totalCoupons >= 2) || (T <= 1.0 + 1.0e-12);
                if (useSimple)
                    return (fv / targetNpv - 1.0) / T;
                return std::pow(fv / targetNpv, 1.0 / T) - 1.0;
            }

            Real f = Real(int(freq));
            QL_REQUIRE(f > 0.0, "invalid coupon frequency (" << freq << ")");
            Real lowerBound = -f + 1.0e-8;
            Rate safeGuess = std::max<Real>(guess, lowerBound + 1.0e-4);

            ChinaIrrFinder obj(pf, targetNpv, freq, conv);
            NewtonSafe solver;
            solver.setMaxEvaluations(maxIterations);
            solver.setLowerBound(lowerBound);
            Real step = std::max<Real>(std::fabs(safeGuess) / 10.0, 1.0e-3);
            return solver.solve(obj, accuracy, safeGuess, step);
        }

        Leg projectFloatingLeg(const Leg& leg,
                               const Date& settlementDate,
                               Rate referenceRate,
                               bool useTheoreticalDates) {
            Date firstCouponEffDate;
            for (const auto& cf : leg) {
                auto cp = coupon_cast(cf);
                if (cp == nullptr)
                    continue;
                Date effDate = useTheoreticalDates ? cp->accrualEndDate() : cf->date();
                if (effDate <= settlementDate)
                    continue;
                if (firstCouponEffDate == Date() || effDate < firstCouponEffDate)
                    firstCouponEffDate = effDate;
            }

            Leg projectedLeg;
            projectedLeg.reserve(leg.size());
            for (const auto& cf : leg) {
                auto cp = coupon_cast(cf);
                Date effDate = (useTheoreticalDates && cp != nullptr) ? cp->accrualEndDate()
                                                                      : cf->date();
                if (cp != nullptr && effDate <= settlementDate)
                    continue;

                auto flt = ext::dynamic_pointer_cast<FloatingRateCoupon>(cf);
                if (flt != nullptr && firstCouponEffDate != Date() &&
                    effDate > firstCouponEffDate) {
                    Real projRate = flt->gearing() * referenceRate + flt->spread();
                    if (auto capped = ext::dynamic_pointer_cast<CappedFlooredCoupon>(cf)) {
                        if (capped->isCapped())
                            projRate = std::min<Real>(projRate, capped->cap());
                        if (capped->isFloored())
                            projRate = std::max<Real>(projRate, capped->floor());
                    }
                    projectedLeg.push_back(ext::make_shared<FixedRateCoupon>(
                        flt->date(), flt->nominal(), projRate, flt->dayCounter(),
                        flt->accrualStartDate(), flt->accrualEndDate(),
                        flt->referencePeriodStart(), flt->referencePeriodEnd(),
                        flt->exCouponDate()));
                } else {
                    projectedLeg.push_back(cf);
                }
            }
            return projectedLeg;
        }

        Time computeDuration(const EvalResult& res, Rate y, Duration::Type type) {
            if (res.npv == 0.0)
                return 0.0;
            switch (type) {
              case Duration::Simple:
                return res.weightedTime / res.npv;
              case Duration::Modified:
                return -res.d1 / res.npv;
              case Duration::Macaulay:
                if (res.isSimple)
                    return res.weightedTime / res.npv;
                return (1.0 + y / res.freqUsed) * (-res.d1 / res.npv);
              default:
                QL_FAIL("unknown duration type");
            }
        }

        Real computeBpv(const EvalResult& res) {
            if (res.npv == 0.0)
                return 0.0;
            Real modDur = -res.d1 / res.npv;
            Real convx = res.d2 / res.npv;
            Real delta = -modDur * res.npv;
            Real gamma = convx * res.npv;
            constexpr double shift = 0.0001;
            return delta * shift + 0.5 * gamma * shift * shift;
        }

    }

    ChinaBondFunctions::Conventions
    ChinaBondFunctions::Conventions::interbank(Frequency freq,
                                               bool useTheoreticalDates,
                                               const Rounding& accruedRounding) {
        Conventions c;
        c.market = China::IB;
        c.couponDayCounter = ActualActual(ActualActual::ISMA);
        c.accruedDayCounter = ActualActual(ActualActual::ISMA);
        c.singlePeriodDayCounter = ActualActual(ActualActual::ChinaBond);
        c.frequency = freq;
        c.useTheoreticalDates = useTheoreticalDates;
        c.accruedRounding = accruedRounding;
        return c;
    }

    ChinaBondFunctions::Conventions
    ChinaBondFunctions::Conventions::exchange(Frequency freq,
                                              bool useTheoreticalDates,
                                              const Rounding& accruedRounding) {
        Conventions c;
        c.market = China::SSE;
        c.couponDayCounter = ActualActual(ActualActual::ISMA);
        c.accruedDayCounter = Actual365Fixed(Actual365Fixed::ChinaExchange);
        c.singlePeriodDayCounter = Actual365Fixed(Actual365Fixed::Standard);
        c.frequency = freq;
        c.useTheoreticalDates = useTheoreticalDates;
        c.accruedRounding = accruedRounding;
        return c;
    }

    Date ChinaBondFunctions::defaultAccrualDate(const Bond& bond, China::Market market) {
        if (market == China::SSE)
            return Date(Settings::instance().evaluationDate()) + 1;
        return bond.settlementDate();
    }

    Real ChinaBondFunctions::accruedAmount(const Bond& bond,
                                           Date settlementDate,
                                           const Conventions& conventions) {
        if (settlementDate == Date())
            settlementDate = defaultAccrualDate(bond, conventions.market);

        if (!BondFunctions::isTradable(bond, settlementDate))
            return 0.0;

        ext::shared_ptr<Coupon> activeCoupon;
        for (const auto& cf : bond.cashflows()) {
            auto cp = coupon_cast(cf);
            if (cp == nullptr)
                continue;
            Date boundary = conventions.useTheoreticalDates ? cp->accrualEndDate() : cp->date();
            if (boundary > settlementDate) {
                activeCoupon = cp;
                break;
            }
        }

        if (!activeCoupon || settlementDate <= activeCoupon->accrualStartDate())
            return 0.0;

        Real notional = bond.notional(settlementDate);
        if (notional == 0.0)
            return 0.0;

        Real accrued = 0.0;
        if (activeCoupon->tradingExCoupon(settlementDate)) {
            Date endDate = std::max(settlementDate, activeCoupon->accrualEndDate());
            accrued = -activeCoupon->nominal() * activeCoupon->rate() *
                      conventions.accruedDayCounter.yearFraction(
                          settlementDate, endDate,
                          activeCoupon->referencePeriodStart(),
                          activeCoupon->referencePeriodEnd());
        } else {
            Date endDate = std::min(settlementDate, activeCoupon->accrualEndDate());
            accrued = activeCoupon->nominal() * activeCoupon->rate() *
                      conventions.accruedDayCounter.yearFraction(
                          activeCoupon->accrualStartDate(), endDate,
                          activeCoupon->referencePeriodStart(),
                          activeCoupon->referencePeriodEnd());
        }

        Real result = accrued * 100.0 / notional;
        return conventions.accruedRounding(result);
    }

    Real ChinaBondFunctions::dirtyPrice(const Bond& bond,
                                        Rate yield,
                                        Date settlementDate,
                                        const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        PreparedFlows pf = extractScheduleFlows(bond.cashflows(), bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, bond.cashflows(), conventions.frequency);
        EvalResult res = evaluateChinaFlows(pf, yield, freq, conventions);
        return res.npv * 100.0 / bond.notional(settlementDate);
    }

    Real ChinaBondFunctions::cleanPrice(const Bond& bond,
                                        Rate yield,
                                        Date settlementDate,
                                        const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        return dirtyPrice(bond, yield, settlementDate, conventions) -
               bondAccrued(bond, settlementDate, conventions);
    }

    Rate ChinaBondFunctions::yield(const Bond& bond,
                                   Bond::Price price,
                                   Date settlementDate,
                                   const Conventions& conventions,
                                   Real accuracy,
                                   Size maxIterations,
                                   Rate guess) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        Real amount = price.amount();
        if (price.type() == Bond::Price::Clean)
            amount += bondAccrued(bond, settlementDate, conventions);
        amount /= 100.0 / bond.notional(settlementDate);

        PreparedFlows pf = extractScheduleFlows(bond.cashflows(), bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, bond.cashflows(), conventions.frequency);
        return solveChinaYield(pf, amount, freq, conventions, accuracy, maxIterations, guess);
    }

    Time ChinaBondFunctions::duration(const Bond& bond,
                                      Rate yield,
                                      Duration::Type type,
                                      Date settlementDate,
                                      const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        PreparedFlows pf = extractScheduleFlows(bond.cashflows(), bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, bond.cashflows(), conventions.frequency);
        EvalResult res = evaluateChinaFlows(pf, yield, freq, conventions);
        return computeDuration(res, yield, type);
    }

    Real ChinaBondFunctions::convexity(const Bond& bond,
                                       Rate yield,
                                       Date settlementDate,
                                       const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        PreparedFlows pf = extractScheduleFlows(bond.cashflows(), bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, bond.cashflows(), conventions.frequency);
        EvalResult res = evaluateChinaFlows(pf, yield, freq, conventions);
        if (res.npv == 0.0)
            return 0.0;
        return res.d2 / res.npv;
    }

    Real ChinaBondFunctions::basisPointValue(const Bond& bond,
                                             Rate yield,
                                             Date settlementDate,
                                             const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        PreparedFlows pf = extractScheduleFlows(bond.cashflows(), bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, bond.cashflows(), conventions.frequency);
        EvalResult res = evaluateChinaFlows(pf, yield, freq, conventions);
        return computeBpv(res);
    }

    Real ChinaBondFunctions::yieldValueBasisPoint(const Bond& bond,
                                                  Rate yield,
                                                  Date settlementDate,
                                                  const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        PreparedFlows pf = extractScheduleFlows(bond.cashflows(), bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, bond.cashflows(), conventions.frequency);
        EvalResult res = evaluateChinaFlows(pf, yield, freq, conventions);
        if (res.npv == 0.0 || res.d1 == 0.0)
            return 0.0;
        return 0.01 / res.d1;
    }

    Real ChinaBondFunctions::dirtyPrice(const Bond& bond,
                                        Spread discountMargin,
                                        Rate referenceRate,
                                        Date settlementDate,
                                        const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        Leg projected = projectFloatingLeg(bond.cashflows(), settlementDate, referenceRate,
                                           conventions.useTheoreticalDates);
        PreparedFlows pf = extractScheduleFlows(projected, bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, projected, conventions.frequency);
        EvalResult res = evaluateChinaFlows(pf, referenceRate + discountMargin, freq, conventions);
        return res.npv * 100.0 / bond.notional(settlementDate);
    }

    Real ChinaBondFunctions::cleanPrice(const Bond& bond,
                                        Spread discountMargin,
                                        Rate referenceRate,
                                        Date settlementDate,
                                        const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        return dirtyPrice(bond, discountMargin, referenceRate, settlementDate, conventions) -
               bondAccrued(bond, settlementDate, conventions);
    }

    Spread ChinaBondFunctions::discountMargin(const Bond& bond,
                                              Bond::Price price,
                                              Rate referenceRate,
                                              Date settlementDate,
                                              const Conventions& conventions,
                                              Real accuracy,
                                              Size maxIterations,
                                              Spread guess) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        Real amount = price.amount();
        if (price.type() == Bond::Price::Clean)
            amount += bondAccrued(bond, settlementDate, conventions);
        amount /= 100.0 / bond.notional(settlementDate);

        Leg projected = projectFloatingLeg(bond.cashflows(), settlementDate, referenceRate,
                                           conventions.useTheoreticalDates);
        PreparedFlows pf = extractScheduleFlows(projected, bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, projected, conventions.frequency);
        Rate totalYield = solveChinaYield(pf, amount, freq, conventions, accuracy,
                                          maxIterations, referenceRate + guess);
        return totalYield - referenceRate;
    }

    Time ChinaBondFunctions::spreadDuration(const Bond& bond,
                                            Spread discountMargin,
                                            Rate referenceRate,
                                            Date settlementDate,
                                            const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        Leg projected = projectFloatingLeg(bond.cashflows(), settlementDate, referenceRate,
                                           conventions.useTheoreticalDates);
        PreparedFlows pf = extractScheduleFlows(projected, bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, projected, conventions.frequency);
        Rate yEff = referenceRate + discountMargin;
        EvalResult res = evaluateChinaFlows(pf, yEff, freq, conventions);
        return computeDuration(res, yEff, Duration::Modified);
    }

    Real ChinaBondFunctions::spreadConvexity(const Bond& bond,
                                             Spread discountMargin,
                                             Rate referenceRate,
                                             Date settlementDate,
                                             const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        Leg projected = projectFloatingLeg(bond.cashflows(), settlementDate, referenceRate,
                                           conventions.useTheoreticalDates);
        PreparedFlows pf = extractScheduleFlows(projected, bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, projected, conventions.frequency);
        EvalResult res = evaluateChinaFlows(pf, referenceRate + discountMargin, freq, conventions);
        if (res.npv == 0.0)
            return 0.0;
        return res.d2 / res.npv;
    }

    Real ChinaBondFunctions::spreadBasisPointValue(const Bond& bond,
                                                   Spread discountMargin,
                                                   Rate referenceRate,
                                                   Date settlementDate,
                                                   const Conventions& conventions) {
        settlementDate = resolveSettlement(bond, settlementDate, conventions);
        QL_REQUIRE(BondFunctions::isTradable(bond, settlementDate),
                   "non tradable at " << settlementDate <<
                   " (maturity being " << bond.maturityDate() << ")");

        Leg projected = projectFloatingLeg(bond.cashflows(), settlementDate, referenceRate,
                                           conventions.useTheoreticalDates);
        PreparedFlows pf = extractScheduleFlows(projected, bond.maturityDate(),
                                                settlementDate, conventions.useTheoreticalDates);
        Frequency freq = inferFrequency(bond, projected, conventions.frequency);
        EvalResult res = evaluateChinaFlows(pf, referenceRate + discountMargin, freq, conventions);
        return computeBpv(res);
    }

}
