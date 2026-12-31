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

/*! \file lpr.hpp
    \brief China Loan Prime Rate (LPR) indexes
*/

#ifndef quantlib_lpr_hpp
#define quantlib_lpr_hpp

#include <ql/indexes/iborindex.hpp>

namespace QuantLib {

    //! China Loan Prime Rate (LPR) index
    /*! Published by the National Interbank Funding Center (CFETS). */
    class LPR : public IborIndex {
      public:
        explicit LPR(const Period& tenor,
                     const Handle<YieldTermStructure>& h = {});

        ext::shared_ptr<IborIndex>
        clone(const Handle<YieldTermStructure>& forwarding) const override;
    };

    //! 1-year China LPR index
    class LPR1Y : public LPR {
      public:
        explicit LPR1Y(const Handle<YieldTermStructure>& h = {})
        : LPR(Period(1, Years), h) {}
    };

    //! 5-year China LPR index
    class LPR5Y : public LPR {
      public:
        explicit LPR5Y(const Handle<YieldTermStructure>& h = {})
        : LPR(Period(5, Years), h) {}
    };

}

#endif
