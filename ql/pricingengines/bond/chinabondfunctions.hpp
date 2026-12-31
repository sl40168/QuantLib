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

/*! \file chinabondfunctions.hpp
    \brief China interbank (CFETS/ChinaBond) and exchange bond analytics
*/

#ifndef quantlib_china_bond_functions_hpp
#define quantlib_china_bond_functions_hpp

#include <ql/cashflows/duration.hpp>
#include <ql/instruments/bond.hpp>
#include <ql/math/rounding.hpp>
#include <ql/time/calendars/china.hpp>
#include <ql/time/daycounter.hpp>
#include <ql/time/daycounters/actualactual.hpp>

namespace QuantLib {

    //! China bond pricing, yield, discount margin, and risk analytics
    /*! Implements the official PBC 2007-200 / CFETS / ChinaBond formulas for
        China Interbank Bond Market (`China::IB`) bonds, with decoupled coupon
        and accrued day-count conventions to support China Exchange
        (`China::SSE`) bonds cleanly:

        - Multi-period coupon bonds (n >= 2): compounded at frequency f with
          fractional first period w = d / TS.
        - Final coupon period (n == 1) and single-flow discount/bullet bonds
          with remaining maturity <= 1Y: simple interest using TY (365/366)
          or Actual/365 Fixed.
        - Single-flow discount/bullet bonds with remaining maturity > 1Y:
          annual compounding using T = m + d / TY or Actual/365 Fixed.
        - Floating-rate bonds: discount margin (dm) and spread risk measures
          with the current coupon kept fixed and future coupons projected at
          gearing * referenceRate + spread (respecting caps/floors).
    */
    struct ChinaBondFunctions {
        //! Market calculation conventions for China bonds
        struct Conventions {
            China::Market market = China::IB;
            DayCounter couponDayCounter = ActualActual(ActualActual::ISMA);
            DayCounter accruedDayCounter = ActualActual(ActualActual::ISMA);
            DayCounter singlePeriodDayCounter = ActualActual(ActualActual::ChinaBond);
            Frequency frequency = NoFrequency;
            bool useTheoreticalDates = true;
            Rounding accruedRounding;

            //! Standard China Interbank Bond Market (CIBM / CFETS / ChinaBond) conventions
            static Conventions interbank(Frequency freq = NoFrequency,
                                         bool useTheoreticalDates = true,
                                         const Rounding& accruedRounding = Rounding());
            //! China Exchange (SSE / SZSE) conventions
            static Conventions exchange(Frequency freq = NoFrequency,
                                        bool useTheoreticalDates = true,
                                        const Rounding& accruedRounding = Rounding());
        };

        //! Default effective valuation/accrual date for a trade evaluated at
        //! Settings::evaluationDate().
        /*! Used when `settlementDate == Date()` across `ChinaBondFunctions`.
            Returns `bond.settlementDate()` for `China::IB` (half-open
            `[prevCoupon, settlement)`) and `evaluationDate + 1` calendar day
            for `China::SSE` (inclusive of trade day `T`).
        */
        static Date defaultAccrualDate(const Bond& bond,
                                       China::Market market = China::IB);

        //! \name Accrued interest
        //@{
        static Real accruedAmount(const Bond& bond,
                                  Date settlementDate = Date(),
                                  const Conventions& conventions = Conventions::interbank());
        //@}

        //! \name Fixed-rate, discount, and bullet bond price/yield/risk functions
        //@{
        static Real cleanPrice(const Bond& bond,
                               Rate yield,
                               Date settlementDate = Date(),
                               const Conventions& conventions = Conventions::interbank());
        static Real dirtyPrice(const Bond& bond,
                               Rate yield,
                               Date settlementDate = Date(),
                               const Conventions& conventions = Conventions::interbank());
        static Rate yield(const Bond& bond,
                          Bond::Price price,
                          Date settlementDate = Date(),
                          const Conventions& conventions = Conventions::interbank(),
                          Real accuracy = 1.0e-10,
                          Size maxIterations = 100,
                          Rate guess = 0.03);
        static Time duration(const Bond& bond,
                             Rate yield,
                             Duration::Type type = Duration::Modified,
                             Date settlementDate = Date(),
                             const Conventions& conventions = Conventions::interbank());
        static Real convexity(const Bond& bond,
                              Rate yield,
                              Date settlementDate = Date(),
                              const Conventions& conventions = Conventions::interbank());
        static Real basisPointValue(const Bond& bond,
                                    Rate yield,
                                    Date settlementDate = Date(),
                                    const Conventions& conventions = Conventions::interbank());
        static Real yieldValueBasisPoint(const Bond& bond,
                                         Rate yield,
                                         Date settlementDate = Date(),
                                         const Conventions& conventions = Conventions::interbank());
        //@}

        //! \name Floating-rate bond discount margin and spread risk functions
        //@{
        static Real cleanPrice(const Bond& bond,
                               Spread discountMargin,
                               Rate referenceRate,
                               Date settlementDate = Date(),
                               const Conventions& conventions = Conventions::interbank());
        static Real dirtyPrice(const Bond& bond,
                               Spread discountMargin,
                               Rate referenceRate,
                               Date settlementDate = Date(),
                               const Conventions& conventions = Conventions::interbank());
        static Spread discountMargin(const Bond& bond,
                                     Bond::Price price,
                                     Rate referenceRate,
                                     Date settlementDate = Date(),
                                     const Conventions& conventions = Conventions::interbank(),
                                     Real accuracy = 1.0e-10,
                                     Size maxIterations = 100,
                                     Spread guess = 0.0);
        static Time spreadDuration(const Bond& bond,
                                   Spread discountMargin,
                                   Rate referenceRate,
                                   Date settlementDate = Date(),
                                   const Conventions& conventions = Conventions::interbank());
        static Real spreadConvexity(const Bond& bond,
                                    Spread discountMargin,
                                    Rate referenceRate,
                                    Date settlementDate = Date(),
                                    const Conventions& conventions = Conventions::interbank());
        static Real spreadBasisPointValue(const Bond& bond,
                                          Spread discountMargin,
                                          Rate referenceRate,
                                          Date settlementDate = Date(),
                                          const Conventions& conventions = Conventions::interbank());
        //@}
    };

}

#endif
