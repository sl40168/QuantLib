# Implementation Plan: China Bond Market (`China::IB` + `China::SSE` Extensibility) in QuantLib

## 1. Goal Description

Add comprehensive, non-breaking support for the **China Interbank Bond Market (`China::IB` / CIBM / CFETS / ChinaBond)** to QuantLib following **PBC `银发〔2007〕200号`** (*《中国人民银行关于完善全国银行间债券市场债券到期收益率计算标准有关事项的通知》*) and **CFETS / ChinaBond** standards, with:
- **External calendar config-file loading** for `China::IB` and `China::SSE` so annual State Council holiday and working-weekend (`调休工作日`) schedules can be updated without releasing new C++ code every year.
- **Core QuantLib extensions**: `ActualActual::ChinaBond` anniversary-year day counter ($TY \in \{365, 366\}$), China.IB benchmark indexes `LPR` (`LPR1Y`, `LPR5Y`) and `FR007`, market-agnostic `BondFunctions::discountMargin`, and a unified `ChinaBondFunctions` analytics engine.
- **Dedicated China bond instruments**: `ChinaFixedRateBond`, `ChinaDiscountBond`, `ChinaBulletBond`, and `ChinaFloatingRateBond`.
- **Future-proof `China::Market` extensibility** for **China Exchange (`China::SSE` / SZSE)** bonds, including decoupled coupon vs. accrued day-count conventions ($f > 1$ semi-annual/quarterly bonds).

```mermaid
flowchart TD
    CAL["ql/time/calendars/china.{hpp,cpp}<br/>China::IB & China::SSE + External Config File Loader"] --> IDX["ql/indexes/ibor/<br/>Shibor (existing), LPR / LPR1Y / LPR5Y (NEW), FR007 (NEW)"]
    CAL --> BONDS["ql/instruments/bonds/chinabond.{hpp,cpp}<br/>ChinaFixedRateBond, ChinaDiscountBond,<br/>ChinaBulletBond, ChinaFloatingRateBond"]
    DC["ql/time/daycounters/actualactual.{hpp,cpp}<br/>+ ActualActual::ChinaBond (TY = 365/366)<br/>+ existing ISMA & Actual365Fixed::NoLeap"] --> FUNC["ql/pricingengines/bond/chinabondfunctions.{hpp,cpp}<br/>Conventions::interbank() / exchange()<br/>Accrued, Price, YTM, Duration, Convexity, BPV, DM"]
    DC --> BONDS
    BF["ql/pricingengines/bond/bondfunctions.{hpp,cpp}<br/>+ BondFunctions::discountMargin"] --> FUNC
    IDX --> BONDS
    FUNC --> BONDS
    BONDS --> TESTS["test-suite/chinabond.cpp<br/>ChinaBondTests (deterministic unit & FD tests)"]
```

---

## 2. User Review Required

> [!IMPORTANT]
> **Key Design Decisions Confirmed During Planning**
> 1. **External Calendar File Loading**: `China(China::IB)` retains its built-in 2004–2027 holidays and `workingWeekends` table, and adds both global startup loaders (`China::loadCalendarFile` / `loadCalendarStream`) and isolated per-instance loaders (`China(Market, configFile)` / `China::fromStream`) parsing a zero-dependency UTF-8 CSV/text format (`holiday` / `working_weekend` / `workday`).
> 2. **Holiday Coupon Dates (`useTheoreticalDates`)**: Defaults to `useTheoreticalDates = true` per PBC `银发〔2007〕200号` (theoretical coupon dates for YTM, invariant to unannounced future holidays), while `useTheoreticalDates = false` discounts on `Following`-adjusted payment dates (e.g., CFETS NCD `预计兑付日`). Curve-based `DiscountingBondEngine` always discounts on actual adjusted `paymentDate`.
> 3. **Half-Open Settlement-Day Accrual (`算头不算尾`)**: For `China::IB`, accrued interest covers `[prevCoupon, settlementDate)` (settlement day belongs to the buyer). For `China::SSE` standard cash trading, ownership transfers at end of trade day $T$, so default accrued interest covers `[prevCoupon, T]` inclusive (`[prevCoupon, T + 1 calendar day)`) under `Actual365Fixed(NoLeap)` without adding weekend days on Friday trades.
> 4. **Discount Bond Clean/Dirty Pricing**: Dirty price always comes from discounting maturity redemption $M$ at yield $y$ (simple $\le 1\text{Y}$, annual compounded $> 1\text{Y}$). Accrued interest supports both CFETS straight-line amortization of $(M - P_{\text{issue}})$ over `[startDate, maturityDate)` when `issuePrice` is provided, and pure zero-coupon ($AI = 0$) when `issuePrice == Null<Real>()`.
> 5. **Accrued Interest Rounding**: Unrounded full-precision `Real` by default (AAD-safe); all `China*Bond` classes accept an optional `Rounding` parameter (e.g., `ClosestRounding(4)`, `ClosestRounding(5)`, or `ClosestRounding(8)`).
> 6. **Wind Verification Note**: Live Wind MCP probe returned `AUTH_ERROR` (`WIND_API_KEY` not configured). Once `WIND_API_KEY` is configured or Wind terminal snapshots are provided, Wind cross-check regression cases can be added directly into `test-suite/chinabond.cpp`.
> 7. **Zero Breaking Changes**: All existing QuantLib classes, signatures, calendars, and tests remain 100% unchanged.

---

## 3. Market Rules & Mathematical Specification

### 3.1 `China::IB` vs. `China::SSE` Distinction

| Dimension | Interbank (`China::IB`) — Default | Exchange (`China::SSE` / SZSE) — Built-in Extensibility |
| --- | --- | --- |
| **Calendar** | `China(China::IB)` (open on statutory working weekends `调休工作日`) | `China(China::SSE)` (closed on working weekends) |
| **External Calendar File** | `China::loadCalendarFile(China::IB, path)` / `China(China::IB, path)` | `China::loadCalendarFile(China::SSE, path)` / `China(China::SSE, path)` |
| **Coupon Payment (`amount()`)** | `ActualActual::ISMA` ($100 \cdot C / f$, equal periodic coupons) | `ActualActual::ISMA` ($100 \cdot C / f$, still equal coupons for $f > 1$) |
| **Daily Accrued (`accruedAmount()`)** | `ActualActual::ISMA`: $100 \cdot \frac{C}{f} \cdot \frac{t}{TS}$ (varies with $TS \in \{181..184\}$ for $f=2$; Feb 29 **included**) | `Actual365Fixed(NoLeap)`: $100 \cdot \frac{C}{365} \cdot t_{\text{noleap}}$ (fixed daily rate regardless of $f$ and $TS$; Feb 29 **excluded**; decoupled from `amount()`) |
| **Default Accrual End Date (Trade Date $T$)** | `settlementDate(T)` ($T+0$ or $T+1$ business day on `China::IB`, half-open `[prevCoupon, settlementDate)`) | `T + 1` calendar day (half-open `[prevCoupon, T + 1)` = `[prevCoupon, T]` inclusive; Friday trade does not accrue Sat/Sun) |
| **Single-Period / Zero / Bullet Basis** | `ActualActual::ChinaBond` ($TY \in \{365, 366\}$) or `Actual365Fixed` | `Actual365Fixed(NoLeap)` (or configurable override) |
| **Accrued Rounding** | Unrounded default; optional `ClosestRounding(4)` / `(5)` | Unrounded default; optional `ClosestRounding(8)` |

### 3.2 Yield-to-Price Formulas (PBC `银发〔2007〕200号` & CFETS / ChinaBond)

| Bond Type / State | Day Count | Pricing / Yield Formula |
| --- | --- | --- |
| **Fixed-Rate — Multi-period ($n \ge 2$)** | `ActualActual::ISMA` ($w = d / TS$) | $PV = \sum_{i=1}^{n} \frac{C_i}{(1 + y/f)^{w + i - 1}} + \frac{M}{(1 + y/f)^{w + n - 1}}$ |
| **Fixed-Rate — Final coupon period ($n = 1$)** | `ActualActual::ChinaBond` ($T = d / TY$) or `Actual365Fixed` | $PV = \frac{M + C_{\text{last}}}{1 + y \cdot T}, \quad y = \frac{FV / PV - 1}{T}$ |
| **Discount / Zero / Bullet — Remaining $\le 1\text{Y}$** | `ActualActual::ChinaBond` ($T = d / TY$) or `Actual365Fixed` | $PV = \frac{FV}{1 + y \cdot T}, \quad y = \frac{FV / PV - 1}{T}$ |
| **Discount / Zero / Bullet — Remaining $> 1\text{Y}$** | `ActualActual::ChinaBond` ($T = m + d / TY$) or `Actual365Fixed` | $PV = \frac{FV}{(1 + y)^T}, \quad y = (FV / PV)^{1/T} - 1$ |
| **Floating-Rate — Discount Margin ($dm$)** | Same as Fixed-Rate ($n \ge 2$ vs $n = 1$) | Period 1 keeps already-fixed coupon; future periods $i \ge 2$ project $g_i R_{\text{ref}} + s_i$; discount all cash flows at $y_{\text{eff}} = R_{\text{ref}} + dm$ |

- $TS = \text{days}(T_{k-1}, T_k)$: actual days in the current theoretical coupon period.
- $TY = \text{days}(M_{m+1}, M_m) \in \{365, 366\}$: actual days in the current anniversary year (366 if the anniversary year contains Feb 29, even when settlement falls after Feb 29).
- First and second derivatives ($\frac{\partial PV}{\partial y}$, $\frac{\partial^2 PV}{\partial y^2}$) are computed analytically in all branches for exact Modified/Macaulay/Simple Duration, Convexity, BPV, YVBP, Spread Duration/Convexity/BPV, and `NewtonSafe` IRR solving.

### 3.3 Discount Bond Clean / Dirty Price & Accrued Interest Calculation
For `ChinaDiscountBond` (贴现国债 / 零息同业存单 NCD):
1. **Dirty Price ($P_{\text{dirty}}$) from Yield ($y$)**:
   - Remaining maturity $\le 1\text{Y}$ ($T \le 1$): $P_{\text{dirty}} = \frac{M}{1 + y \cdot T}$
   - Remaining maturity $> 1\text{Y}$ ($T = m + d / TY > 1$): $P_{\text{dirty}} = \frac{M}{(1 + y)^T}$
   - Depends only on redemption $M$, yield $y$, and remaining time $T$ — never on `issuePrice`.
2. **Accrued Interest ($AI$)**:
   - **With `issuePrice` provided** (CFETS / CCDC net-price quoting): straight-line amortization of $(M - P_{\text{issue}})$ over `[startDate, maturityDate)` (`startDate` = value date `起息日`, decoupled from optional tender `issueDate`):
     $$AI(d_s) = (M - P_{\text{issue}}) \times \frac{\text{days}(\text{startDate},\, d_s)}{\text{days}(\text{startDate},\, \text{maturityDate})}$$
     Returns `0.0` when $d_s \le \text{startDate}$ or $d_s \ge \text{maturityDate}$.
   - **Without `issuePrice` (`Null<Real>()`)**: pure zero-coupon convention, $AI(d_s) = 0.0$.
3. **Clean Price ($P_{\text{clean}}$) & Yield Inversion**:
   - $P_{\text{clean}} = P_{\text{dirty}} - AI(d_s)$.
   - Clean price $\to$ yield: reconstruct $P_{\text{dirty}} = P_{\text{clean}} + AI(d_s)$, then invert in closed form.
   - Because `ChinaDiscountBond` overrides `Bond::accruedAmount(Date)`, `DiscountingBondEngine` (`bond.cleanPrice()`), `BondFunctions`, and `ChinaBondFunctions` stay 100% consistent.

### 3.4 Holiday Coupon Cash Flow Processing
When a theoretical coupon date $T_k$ falls on a holiday (e.g., Oct 1 National Day $\to$ postponed via `Following` on `China(China::IB)` to actual payment date $P_k = \text{Oct 9}$):
- **Cash flow amount**: Unadjusted (`顺延不计息`); `Schedule` is `Unadjusted`, payment date is `Following`-adjusted on `China(China::IB)`.
- **Yield-to-price (`useTheoreticalDates = true`, default)**: Discounts on theoretical dates $T_i$ ($w = \text{days}(d_s, T_1) / TS$, exact integer $+1$ spacing).
- **Yield-to-price (`useTheoreticalDates = false`)**: Discounts each cash flow on its `Following`-adjusted payment date $P_i$ (postponed coupon is discounted further while subsequent unshifted coupons return to $w + i - 1$; single-flow NCDs/bills use $d = \text{days}(d_s, P_N)$ matching CFETS `预计兑付日`).
- **Curve pricing (`DiscountingBondEngine`)**: Always discounts cash flows on their actual adjusted `paymentDate` $P_i$.
- **Settlement & half-open accrual**: For a T+1 trade on Sep 30 settling on Oct 9 ($P_k$), the Oct 1 coupon belongs to the seller (record date Sep 30), and buyer pays accrued interest for half-open `[Oct 1, Oct 9)` = 8 days (Oct 1–Oct 8 inclusive; Oct 9 belongs to the buyer).

---

## 4. Proposed Changes

### Component 1: External Config-File Support for `China` Calendar

#### [MODIFY] [china.hpp](file:///c:/Users/sl401/antigravity/QuantLib/ql/time/calendars/china.hpp) & [china.cpp](file:///c:/Users/sl401/antigravity/QuantLib/ql/time/calendars/china.cpp)
- Keep existing `China(Market m = SSE)` with built-in 2004–2027 holidays and `China::IB` `workingWeekends`.
- Add global startup loaders and isolated per-instance loaders:
  ```cpp
  class China : public Calendar {
    public:
      enum Market { SSE, IB };
      China(Market m = SSE);
      China(Market m, const std::string& configFile);

      static China fromStream(Market m, std::istream& input);
      static void loadCalendarFile(Market m, const std::string& filePath);
      static void loadCalendarStream(Market m, std::istream& input);
  };
  ```
- External config file format (UTF-8, optional BOM, `#` comments, blank lines, optional `date,type` header, comma or whitespace delimiter, `\r\n` / `\n`, `DateParser::parseISO`, line-numbered `QL_REQUIRE` errors):
  ```csv
  # China calendar overrides (YYYY-MM-DD, holiday|working_weekend|workday)
  date,type
  2028-01-03,holiday
  2028-01-22,working_weekend
  2028-01-26,holiday
  ```
  - `holiday` / `h` $\to$ `addHoliday(date)`
  - `working_weekend` / `workday` / `w` $\to$ `removeHoliday(date)` (overrides weekend closure so `isBusinessDay(date)` returns `true`).

---

### Component 2: Day Counter (`ActualActual::ChinaBond`)

#### [MODIFY] [actualactual.hpp](file:///c:/Users/sl401/antigravity/QuantLib/ql/time/daycounters/actualactual.hpp) & [actualactual.cpp](file:///c:/Users/sl401/antigravity/QuantLib/ql/time/daycounters/actualactual.cpp)
- Add `ChinaBond` to `ActualActual::Convention` and implement `ActualActual::ChinaBond_Impl` (`name() == "Actual/Actual (ChinaBond)"`):
  - **Forward anniversary stepping** (when `refPeriodStart != Date() && refPeriodEnd != Date()`): steps $S_k = \text{refPeriodStart} + k\text{Y}$ directly (no Feb-29 drift), summing `1.0` for complete anniversary years and `Real(daysBetween(a, b)) / Real(daysBetween(S_k, S_{k+1}))` for partial overlaps.
  - **Backward anniversary stepping** (when no reference period is provided): steps $M_k = d_2 - k\text{Y}$ until $M_{m+1} \le d_1 < M_m$, returning `Real(m) + Real(daysBetween(d1, M_m)) / Real(daysBetween(M_{m+1}, M_m))`.
  - Fully AAD-safe (`Real(...)` conversions, no `auto` on arithmetic).

---

### Component 3: China Interbank Benchmark Indexes (`LPR` & `FR007`)

#### [NEW] `ql/indexes/ibor/lpr.hpp` & `ql/indexes/ibor/lpr.cpp`
- `LPR : public IborIndex` (`"LPR"`, `fixingDays = 1`, `CNYCurrency()`, `China(China::IB)`, `ModifiedFollowing`, `endOfMonth = false`, `Actual365Fixed()`, `clone()`), plus `LPR1Y` (`1*Years`) and `LPR5Y` (`5*Years`).

#### [NEW] `ql/indexes/ibor/fr007.hpp` & `ql/indexes/ibor/fr007.cpp`
- `FR007 : public IborIndex` (`"FR007"`, `7*Days`, `fixingDays = 1`, `CNYCurrency()`, `China(China::IB)`, `Following`, `endOfMonth = false`, `Actual365Fixed()`, `clone()`).

#### [MODIFY] [ql/indexes/ibor/all.hpp](file:///c:/Users/sl401/antigravity/QuantLib/ql/indexes/ibor/all.hpp) & [ql/indexes/ibor/Makefile.am](file:///c:/Users/sl401/antigravity/QuantLib/ql/indexes/ibor/Makefile.am)
- Register `fr007.{hpp,cpp}` and `lpr.{hpp,cpp}` in alphabetical order.

---

### Component 4: Core Pricing & Analytics (`BondFunctions` & `ChinaBondFunctions`)

#### [MODIFY] [bondfunctions.hpp](file:///c:/Users/sl401/antigravity/QuantLib/ql/pricingengines/bond/bondfunctions.hpp) & [bondfunctions.cpp](file:///c:/Users/sl401/antigravity/QuantLib/ql/pricingengines/bond/bondfunctions.cpp)
- Add general-purpose `BondFunctions::discountMargin(...)` for floating-rate bonds.

#### [NEW] `ql/pricingengines/bond/chinabondfunctions.hpp` & `ql/pricingengines/bond/chinabondfunctions.cpp`
- `struct ChinaBondFunctions`:
  - `Conventions` struct (`market`, `couponDayCounter`, `accruedDayCounter`, `singlePeriodDayCounter`, `frequency`, `useTheoreticalDates`) with static presets `Conventions::interbank(...)` and `Conventions::exchange(...)`.
  - Methods: `accruedAmount`, `cleanPrice`, `dirtyPrice`, `yield`, `duration` (`Simple`, `Modified`, `Macaulay`), `convexity`, `basisPointValue`, `yieldValueBasisPoint`, and floating-rate `cleanPrice(dm, refRate)`, `dirtyPrice(dm, refRate)`, `discountMargin`, `spreadDuration`, `spreadConvexity`, `spreadBasisPointValue`.

#### [MODIFY] [ql/pricingengines/bond/all.hpp](file:///c:/Users/sl401/antigravity/QuantLib/ql/pricingengines/bond/all.hpp) & [ql/pricingengines/bond/Makefile.am](file:///c:/Users/sl401/antigravity/QuantLib/ql/pricingengines/bond/Makefile.am)
- Register `chinabondfunctions.{hpp,cpp}`.

---

### Component 5: Dedicated China Bond Classes

#### [NEW] `ql/instruments/bonds/chinabond.hpp` & `ql/instruments/bonds/chinabond.cpp`
All four classes store `China::Market market_` (defaulting to `China::IB`) and `ChinaBondFunctions::Conventions conventions_`, accept an optional custom `Calendar` (e.g., an isolated file-backed `China(China::IB, filePath)`) and optional `Rounding`:
1. **`ChinaFixedRateBond : public FixedRateBond`**: date-based and schedule-based constructors; unadjusted accrual schedule + `Following` payment dates; decoupled `accruedAmount()`; `market()`, `chinaConventions()`, `chinaCleanPrice`, `chinaDirtyPrice`, `chinaYield`, `chinaDuration`, `chinaConvexity`, `chinaBasisPointValue`.
2. **`ChinaDiscountBond : public ZeroCouponBond`**: accepts `startDate` (`起息日`), `maturityDate`, optional `issuePrice = Null<Real>()`, optional `issueDate` (defaults to `startDate`), configurable `yieldDayCounter` (`ActualActual::ChinaBond` or `Actual365Fixed`), overrides `accruedAmount(Date)` for linear discount amortization or zero accrual; exposes `issuePrice()`, `startDate()`, `chinaCleanPrice`, `chinaDirtyPrice`, `chinaYield`, `chinaDuration`, `chinaConvexity`, `chinaBasisPointValue`.
3. **`ChinaBulletBond : public Bond`**: single `FixedRateCoupon` over `[startDate, maturityDate]` (`ActualActual::ChinaBond` or `Actual365Fixed`) + single `Redemption`; overrides `accruedAmount(Date)`; exposes `couponRate()`, `chinaCleanPrice`, `chinaDirtyPrice`, `chinaYield`, `chinaDuration`, `chinaConvexity`, `chinaBasisPointValue`.
4. **`ChinaFloatingRateBond : public FloatingRateBond`**: works with `Shibor`, `LPR` (`LPR1Y`, `LPR5Y`), and `FR007`; exposes `discountMargin`, `chinaCleanPrice(dm, refRate)`, `chinaDirtyPrice(dm, refRate)`, `spreadDuration`, `spreadConvexity`, `spreadBasisPointValue`, and `chinaYield`.

#### [MODIFY] [ql/instruments/bonds/all.hpp](file:///c:/Users/sl401/antigravity/QuantLib/ql/instruments/bonds/all.hpp) & [ql/instruments/bonds/Makefile.am](file:///c:/Users/sl401/antigravity/QuantLib/ql/instruments/bonds/Makefile.am)
- Register `chinabond.{hpp,cpp}`.

---

### Component 6: Build-System Registration (All 3 Build Systems)

Per [`.agents/registering-new-files.md`](file:///c:/Users/sl401/antigravity/QuantLib/.agents/registering-new-files.md):
- **[MODIFY]** [ql/CMakeLists.txt](file:///c:/Users/sl401/antigravity/QuantLib/ql/CMakeLists.txt)
- **[MODIFY]** [QuantLib.vcxproj](file:///c:/Users/sl401/antigravity/QuantLib/QuantLib.vcxproj) & [QuantLib.vcxproj.filters](file:///c:/Users/sl401/antigravity/QuantLib/QuantLib.vcxproj.filters)
- **[MODIFY]** [test-suite/CMakeLists.txt](file:///c:/Users/sl401/antigravity/QuantLib/test-suite/CMakeLists.txt), [test-suite/Makefile.am](file:///c:/Users/sl401/antigravity/QuantLib/test-suite/Makefile.am), [test-suite/testsuite.vcxproj](file:///c:/Users/sl401/antigravity/QuantLib/test-suite/testsuite.vcxproj), [test-suite/testsuite.vcxproj.filters](file:///c:/Users/sl401/antigravity/QuantLib/test-suite/testsuite.vcxproj.filters)

---

### Component 7: Deterministic Unit Tests

#### [NEW] `test-suite/chinabond.cpp` (`ChinaBondTests` suite)
All tests use fixed deterministic dates, `BOOST_TEST_MESSAGE("Testing ...");`, and `QL_CHECK_CLOSE` / `QL_CHECK_SMALL`:
1. `testChinaCalendarExternalConfig` — isolated (`China::fromStream`, `China(China::IB, filePath)`) & global (`China::loadCalendarFile` + `resetAddedAndRemovedHolidays()` cleanup), 2028+ holidays & working weekends, UTF-8 BOM, comments, header row, malformed-line error checks, and `China::SSE` loading.
2. `testChinaWorkingWeekendBondBehavior` — T+1 settlement landing on working weekends (Sat Feb 14, 2026 & Sun Jan 4, 2026), `Following` coupon postponement onto/staying on working weekends, FRN fixing stepping onto working weekends.
3. `testChinaBondDayCounter` — leap/non-leap backward $m + d / TY$ (`[2024-03-15, 2024-09-15] = 184/366`, `[2024-01-15, 2026-06-01] = 2 + 138/366`, Feb-29 stability) and forward bullet accrual (3Y bullet $= 3.0$, $291/366$, $1 + 92/365$, 182D $= 182/366$).
4. `testChinaFixedRateBond` — multi-period ($n \ge 2$) and final-period ($n = 1$) annual & semi-annual bonds against closed-form PBC `银发〔2007〕200号` equations; Oct 1 $\to$ Oct 9 holiday postponement (theoretical vs. adjusted YTM, half-open `[Oct 1, Oct 9)` = 8 days accrual, `DiscountingBondEngine`); accrued rounding (`Rounding()` vs `ClosestRounding(4/5)`); finite-difference verification of Duration, Convexity, BPV, YVBP.
5. `testChinaIBvsSSEAccruedInterest` — same semi-annual ($f = 2$, $C = 4\%$) bond under `China::IB` vs `China::SSE`: both pay exact `2.00` coupons while SSE accrues at $4\%/365$ skipping Feb 29 (including 184-day overshoot and Friday trade `T + 1 calendar day` vs. IB `T + 1 business day`).
6. `testChinaDiscountBond` — $\le 1\text{Y}$ simple vs. $> 1\text{Y}$ annual compounded, `ActualActual::ChinaBond` vs. `Actual365Fixed` NCD, `issuePrice` linear accrual (`startDate` vs. `issueDate`) vs. zero accrual, clean/dirty price identity, theoretical vs. adjusted (`预计兑付日`) maturity date, finite-difference sensitivities.
7. `testChinaBulletBond` — 3Y bullet bond across leap/non-leap years, 1Y regime boundary transition, sub-year SCP under Act/Act and Act/365.
8. `testChinaFloatingRateBondAndIndexes` — `LPR` (`LPR1Y`, `LPR5Y`), `FR007`, `Shibor(3*Months)` properties & `clone()`; `discountMargin` $\leftrightarrow$ price round-trip ($n \ge 2$ and $n = 1$); `BondFunctions::discountMargin`; finite-difference verification of spread duration/convexity/BPV.
9. `testObservability` — changing discount curve `SimpleQuote`, index fixing, or `Settings::instance().evaluationDate()` invalidates cached `NPV()` / `cleanPrice()` / `dirtyPrice()`.

---

## 5. Verification Plan

### Automated Build & Tests
```powershell
cmake -B build/vs2022 -G "Visual Studio 17 2022" -A x64 `
    -DBOOST_ROOT="C:/Users/sl401/dev/boost_1_82_0" `
    -DQL_BUILD_TEST_SUITE=ON -DQL_BUILD_EXAMPLES=OFF `
    -DQL_COMPILE_WARNING_AS_ERROR=ON
cmake --build build/vs2022 --config Release --target quantlib-test-suite -j

./build/vs2022/test-suite/Release/quantlib-test-suite.exe --log_level=message --run_test=QuantLibTests/ChinaBondTests
./build/vs2022/test-suite/Release/quantlib-test-suite.exe --log_level=message --run_test=QuantLibTests/CalendarTests
./build/vs2022/test-suite/Release/quantlib-test-suite.exe --log_level=message --run_test=QuantLibTests/DayCounterTests
./build/vs2022/test-suite/Release/quantlib-test-suite.exe --log_level=message --run_test=QuantLibTests/BondsTests
./build/vs2022/test-suite/Release/quantlib-test-suite.exe --log_level=message --run_test=QuantLibTests/CashFlowsTests
./build/vs2022/test-suite/Release/quantlib-test-suite.exe --log_level=message --run_test=QuantLibTests/IndexesTests
```

### Standards & Manual Verification
- Verify C++17 baseline + C++20/26 clean (`int(enum)` for enum arithmetic), AAD-compatible `Real` usage (`AGENTS.md` §3.5), self-contained headers, and all 3 build systems (CMake, Autotools, Visual Studio) in sync.
- Spot-check concrete numerical examples against closed-form PBC `银发〔2007〕200号` formulas (and Wind snapshots once provided / `WIND_API_KEY` configured).
