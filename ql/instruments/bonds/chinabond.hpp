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

/*! \file chinabond.hpp
    \brief China interbank (China::IB) and exchange (China::SSE) bond instruments
*/

#ifndef quantlib_china_bond_hpp
#define quantlib_china_bond_hpp

#include <ql/instruments/bonds/fixedratebond.hpp>
#include <ql/instruments/bonds/floatingratebond.hpp>
#include <ql/instruments/bonds/zerocouponbond.hpp>
#include <ql/pricingengines/bond/chinabondfunctions.hpp>
#include <ql/time/calendars/china.hpp>

namespace QuantLib {

    //! China fixed-rate bond (CGB, policy bank bond, MTN, corporate bond)
    /*! Supports both China Interbank (`China::IB`) and China Exchange
        (`China::SSE`) conventions with decoupled coupon and accrued
        day-count rules.

        \ingroup instruments
    */
    class ChinaFixedRateBond : public FixedRateBond {
      public:
        ChinaFixedRateBond(Natural settlementDays,
                           Real faceAmount,
                           const Date& startDate,
                           const Date& maturityDate,
                           Frequency frequency,
                           Rate couponRate,
                           China::Market market = China::IB,
                           const Calendar& calendar = Calendar(),
                           const DayCounter& accrualDayCounter = DayCounter(),
                           const DayCounter& singlePeriodDayCounter = DayCounter(),
                           BusinessDayConvention paymentConvention = Following,
                           Real redemption = 100.0,
                           const Date& issueDate = Date(),
                           const Rounding& accruedRounding = Rounding(),
                           bool useTheoreticalDates = true);

        ChinaFixedRateBond(Natural settlementDays,
                           Real faceAmount,
                           Schedule schedule,
                           const std::vector<Rate>& coupons,
                           China::Market market = China::IB,
                           const Calendar& calendar = Calendar(),
                           const DayCounter& accrualDayCounter = DayCounter(),
                           const DayCounter& singlePeriodDayCounter = DayCounter(),
                           BusinessDayConvention paymentConvention = Following,
                           Real redemption = 100.0,
                           const Date& issueDate = Date(),
                           const Rounding& accruedRounding = Rounding(),
                           bool useTheoreticalDates = true);

        //! \name Inspectors
        //@{
        China::Market market() const { return market_; }
        const ChinaBondFunctions::Conventions& chinaConventions() const { return conventions_; }
        //@}

        //! \name Bond interface
        //@{
        Real accruedAmount(Date d = Date()) const override;
        //@}

        //! \name ChinaBondFunctions convenience wrappers
        //@{
        Real chinaCleanPrice(Rate yield, Date settlementDate = Date()) const;
        Real chinaDirtyPrice(Rate yield, Date settlementDate = Date()) const;
        Rate chinaYield(Bond::Price price,
                        Date settlementDate = Date(),
                        Real accuracy = 1.0e-10,
                        Size maxIterations = 100,
                        Rate guess = 0.03) const;
        Time chinaDuration(Rate yield,
                           Duration::Type type = Duration::Modified,
                           Date settlementDate = Date()) const;
        Real chinaConvexity(Rate yield, Date settlementDate = Date()) const;
        Real chinaBasisPointValue(Rate yield, Date settlementDate = Date()) const;
        //@}

      private:
        China::Market market_;
        ChinaBondFunctions::Conventions conventions_;
    };

    //! China discount / zero-coupon bond (discount CGB, NCD)
    /*! Dirty price is obtained by discounting the redemption value (simple
        interest for remaining maturity <= 1Y, annual compounding for > 1Y).
        When `issuePrice` is supplied, accrued interest follows CFETS/ChinaBond
        straight-line amortization of `(redemption - issuePrice)` over
        `[startDate, maturityDate)`; when `issuePrice` is null, accrued
        interest is zero.

        \ingroup instruments
    */
    class ChinaDiscountBond : public ZeroCouponBond {
      public:
        ChinaDiscountBond(Natural settlementDays,
                          Real faceAmount,
                          const Date& startDate,
                          const Date& maturityDate,
                          Real issuePrice = Null<Real>(),
                          China::Market market = China::IB,
                          const Calendar& calendar = Calendar(),
                          const DayCounter& yieldDayCounter = DayCounter(),
                          BusinessDayConvention paymentConvention = Following,
                          Real redemption = 100.0,
                          const Date& issueDate = Date(),
                          const Rounding& accruedRounding = Rounding(),
                          bool useTheoreticalDates = true);

        //! \name Inspectors
        //@{
        const Date& startDate() const { return startDate_; }
        Real issuePrice() const { return issuePrice_; }
        China::Market market() const { return market_; }
        const ChinaBondFunctions::Conventions& chinaConventions() const { return conventions_; }
        //@}

        //! \name Bond interface
        //@{
        Real accruedAmount(Date d = Date()) const override;
        //@}

        //! \name ChinaBondFunctions convenience wrappers
        //@{
        Real chinaCleanPrice(Rate yield, Date settlementDate = Date()) const;
        Real chinaDirtyPrice(Rate yield, Date settlementDate = Date()) const;
        Rate chinaYield(Bond::Price price,
                        Date settlementDate = Date(),
                        Real accuracy = 1.0e-10,
                        Size maxIterations = 100,
                        Rate guess = 0.03) const;
        Time chinaDuration(Rate yield,
                           Duration::Type type = Duration::Modified,
                           Date settlementDate = Date()) const;
        Real chinaConvexity(Rate yield, Date settlementDate = Date()) const;
        Real chinaBasisPointValue(Rate yield, Date settlementDate = Date()) const;
        //@}

      private:
        Date startDate_;
        Real issuePrice_;
        Real redemption_;
        China::Market market_;
        ChinaBondFunctions::Conventions conventions_;
    };

    //! China bullet-interest bond (到期一次还本付息债 / 利随本清债 / SCP / CP)
    /*! Pays principal and accumulated coupon in a single payment at maturity.
        Uses simple interest for remaining maturity <= 1Y and annual compounding
        for remaining maturity > 1Y.

        \ingroup instruments
    */
    class ChinaBulletBond : public Bond {
      public:
        ChinaBulletBond(Natural settlementDays,
                        Real faceAmount,
                        const Date& startDate,
                        const Date& maturityDate,
                        Rate couponRate,
                        China::Market market = China::IB,
                        const Calendar& calendar = Calendar(),
                        const DayCounter& accrualDayCounter = DayCounter(),
                        BusinessDayConvention paymentConvention = Following,
                        Real redemption = 100.0,
                        const Date& issueDate = Date(),
                        const Rounding& accruedRounding = Rounding(),
                        bool useTheoreticalDates = true);

        //! \name Inspectors
        //@{
        Rate couponRate() const { return couponRate_; }
        China::Market market() const { return market_; }
        const ChinaBondFunctions::Conventions& chinaConventions() const { return conventions_; }
        //@}

        //! \name Bond interface
        //@{
        Real accruedAmount(Date d = Date()) const override;
        //@}

        //! \name ChinaBondFunctions convenience wrappers
        //@{
        Real chinaCleanPrice(Rate yield, Date settlementDate = Date()) const;
        Real chinaDirtyPrice(Rate yield, Date settlementDate = Date()) const;
        Rate chinaYield(Bond::Price price,
                        Date settlementDate = Date(),
                        Real accuracy = 1.0e-10,
                        Size maxIterations = 100,
                        Rate guess = 0.03) const;
        Time chinaDuration(Rate yield,
                           Duration::Type type = Duration::Modified,
                           Date settlementDate = Date()) const;
        Real chinaConvexity(Rate yield, Date settlementDate = Date()) const;
        Real chinaBasisPointValue(Rate yield, Date settlementDate = Date()) const;
        //@}

      private:
        Rate couponRate_;
        China::Market market_;
        ChinaBondFunctions::Conventions conventions_;
    };

    //! China floating-rate bond (Shibor / LPR / FR007 FRN)
    /*! \ingroup instruments
    */
    class ChinaFloatingRateBond : public FloatingRateBond {
      public:
        ChinaFloatingRateBond(Natural settlementDays,
                              Real faceAmount,
                              const Date& startDate,
                              const Date& maturityDate,
                              Frequency frequency,
                              const ext::shared_ptr<IborIndex>& iborIndex,
                              Spread spread = 0.0,
                              Real gearing = 1.0,
                              China::Market market = China::IB,
                              const Calendar& calendar = Calendar(),
                              const DayCounter& accrualDayCounter = DayCounter(),
                              const DayCounter& singlePeriodDayCounter = DayCounter(),
                              BusinessDayConvention paymentConvention = Following,
                              Natural fixingDays = Null<Natural>(),
                              Real redemption = 100.0,
                              const Date& issueDate = Date(),
                              const Rounding& accruedRounding = Rounding(),
                              bool useTheoreticalDates = true);

        ChinaFloatingRateBond(Natural settlementDays,
                              Real faceAmount,
                              Schedule schedule,
                              const ext::shared_ptr<IborIndex>& iborIndex,
                              const std::vector<Real>& gearings = { 1.0 },
                              const std::vector<Spread>& spreads = { 0.0 },
                              const std::vector<Rate>& caps = {},
                              const std::vector<Rate>& floors = {},
                              China::Market market = China::IB,
                              const DayCounter& accrualDayCounter = DayCounter(),
                              const DayCounter& singlePeriodDayCounter = DayCounter(),
                              BusinessDayConvention paymentConvention = Following,
                              Natural fixingDays = Null<Natural>(),
                              Real redemption = 100.0,
                              const Date& issueDate = Date(),
                              const Rounding& accruedRounding = Rounding(),
                              bool useTheoreticalDates = true);

        //! \name Inspectors
        //@{
        China::Market market() const { return market_; }
        const ChinaBondFunctions::Conventions& chinaConventions() const { return conventions_; }
        //@}

        //! \name Bond interface
        //@{
        Real accruedAmount(Date d = Date()) const override;
        //@}

        //! \name ChinaBondFunctions convenience wrappers
        //@{
        Real chinaCleanPrice(Spread discountMargin,
                             Rate referenceRate,
                             Date settlementDate = Date()) const;
        Real chinaDirtyPrice(Spread discountMargin,
                             Rate referenceRate,
                             Date settlementDate = Date()) const;
        Spread discountMargin(Bond::Price price,
                              Rate referenceRate,
                              Date settlementDate = Date(),
                              Real accuracy = 1.0e-10,
                              Size maxIterations = 100,
                              Spread guess = 0.0) const;
        Time spreadDuration(Spread discountMargin,
                            Rate referenceRate,
                            Date settlementDate = Date()) const;
        Real spreadConvexity(Spread discountMargin,
                             Rate referenceRate,
                             Date settlementDate = Date()) const;
        Real spreadBasisPointValue(Spread discountMargin,
                                   Rate referenceRate,
                                   Date settlementDate = Date()) const;
        Rate chinaYield(Bond::Price price,
                        Date settlementDate = Date(),
                        Real accuracy = 1.0e-10,
                        Size maxIterations = 100,
                        Rate guess = 0.03) const;
        //@}

      private:
        China::Market market_;
        ChinaBondFunctions::Conventions conventions_;
    };

    //! China Exchange (SSE / SZSE) fixed-rate bond
    /*! Convenience subclass of ChinaFixedRateBond defaulting to `China::SSE`
        conventions: `China(China::SSE)` calendar (closed on working weekends),
        equal periodic coupons (`ActualActual::ISMA`), daily accrued interest
        using `Actual365Fixed::ChinaExchange`, and single-period simple yield
        using `Actual365Fixed::Standard`.

        \ingroup instruments
    */
    class ChinaSSEFixedRateBond : public ChinaFixedRateBond {
      public:
        ChinaSSEFixedRateBond(Natural settlementDays,
                              Real faceAmount,
                              const Date& startDate,
                              const Date& maturityDate,
                              Frequency frequency,
                              Rate couponRate,
                              const Calendar& calendar = Calendar(),
                              const DayCounter& accrualDayCounter = DayCounter(),
                              const DayCounter& singlePeriodDayCounter = DayCounter(),
                              BusinessDayConvention paymentConvention = Following,
                              Real redemption = 100.0,
                              const Date& issueDate = Date(),
                              const Rounding& accruedRounding = Rounding(),
                              bool useTheoreticalDates = true);

        ChinaSSEFixedRateBond(Natural settlementDays,
                              Real faceAmount,
                              Schedule schedule,
                              const std::vector<Rate>& coupons,
                              const Calendar& calendar = Calendar(),
                              const DayCounter& accrualDayCounter = DayCounter(),
                              const DayCounter& singlePeriodDayCounter = DayCounter(),
                              BusinessDayConvention paymentConvention = Following,
                              Real redemption = 100.0,
                              const Date& issueDate = Date(),
                              const Rounding& accruedRounding = Rounding(),
                              bool useTheoreticalDates = true);
    };

    //! China Exchange (SSE / SZSE) discount / zero-coupon bond
    /*! Convenience subclass of ChinaDiscountBond defaulting to `China::SSE`
        conventions.

        \ingroup instruments
    */
    class ChinaSSEDiscountBond : public ChinaDiscountBond {
      public:
        ChinaSSEDiscountBond(Natural settlementDays,
                             Real faceAmount,
                             const Date& startDate,
                             const Date& maturityDate,
                             Real issuePrice = Null<Real>(),
                             const Calendar& calendar = Calendar(),
                             const DayCounter& yieldDayCounter = DayCounter(),
                             BusinessDayConvention paymentConvention = Following,
                             Real redemption = 100.0,
                             const Date& issueDate = Date(),
                             const Rounding& accruedRounding = Rounding(),
                             bool useTheoreticalDates = true);
    };

    //! China Exchange (SSE / SZSE) bullet-interest bond
    /*! Convenience subclass of ChinaBulletBond defaulting to `China::SSE`
        conventions (`Actual365Fixed::ChinaExchange` accrual and
        `Actual365Fixed::Standard` yield day counter).

        \ingroup instruments
    */
    class ChinaSSEBulletBond : public ChinaBulletBond {
      public:
        ChinaSSEBulletBond(Natural settlementDays,
                           Real faceAmount,
                           const Date& startDate,
                           const Date& maturityDate,
                           Rate couponRate,
                           const Calendar& calendar = Calendar(),
                           const DayCounter& accrualDayCounter = DayCounter(),
                           BusinessDayConvention paymentConvention = Following,
                           Real redemption = 100.0,
                           const Date& issueDate = Date(),
                           const Rounding& accruedRounding = Rounding(),
                           bool useTheoreticalDates = true);
    };

    //! China Exchange (SSE / SZSE) floating-rate bond
    /*! Convenience subclass of ChinaFloatingRateBond defaulting to `China::SSE`
        conventions.

        \ingroup instruments
    */
    class ChinaSSEFloatingRateBond : public ChinaFloatingRateBond {
      public:
        ChinaSSEFloatingRateBond(Natural settlementDays,
                                 Real faceAmount,
                                 const Date& startDate,
                                 const Date& maturityDate,
                                 Frequency frequency,
                                 const ext::shared_ptr<IborIndex>& iborIndex,
                                 Spread spread = 0.0,
                                 Real gearing = 1.0,
                                 const Calendar& calendar = Calendar(),
                                 const DayCounter& accrualDayCounter = DayCounter(),
                                 const DayCounter& singlePeriodDayCounter = DayCounter(),
                                 BusinessDayConvention paymentConvention = Following,
                                 Natural fixingDays = Null<Natural>(),
                                 Real redemption = 100.0,
                                 const Date& issueDate = Date(),
                                 const Rounding& accruedRounding = Rounding(),
                                 bool useTheoreticalDates = true);

        ChinaSSEFloatingRateBond(Natural settlementDays,
                                 Real faceAmount,
                                 Schedule schedule,
                                 const ext::shared_ptr<IborIndex>& iborIndex,
                                 const std::vector<Real>& gearings = { 1.0 },
                                 const std::vector<Spread>& spreads = { 0.0 },
                                 const std::vector<Rate>& caps = {},
                                 const std::vector<Rate>& floors = {},
                                 const DayCounter& accrualDayCounter = DayCounter(),
                                 const DayCounter& singlePeriodDayCounter = DayCounter(),
                                 BusinessDayConvention paymentConvention = Following,
                                 Natural fixingDays = Null<Natural>(),
                                 Real redemption = 100.0,
                                 const Date& issueDate = Date(),
                                 const Rounding& accruedRounding = Rounding(),
                                 bool useTheoreticalDates = true);
    };

}

#endif
