# UI Test Cases

| ID | Screen | US | Steps | Expected Result |
| --- | --- | --- | --- | --- |
| UI-01 | `web/login.html` | US-01 | Submit valid `BQT` credentials; submit invalid credentials 6 times. | Valid login opens session with role `BQT`; invalid login returns 401; 6th failure returns 423 with lockout timestamp. |
| UI-02 | `web/login.html` | US-02, US-15, US-16 | Update contact profile; change password; issue registration code as `BQT` and register matching role. | Profile persists; old password rejected; 8-char code registers matching role once and fails on reuse. |
| UI-03 | `web/household/index.html` | US-03, US-04 | Create household (`0601`..`3099`); edit `area_m2`; inspect history; add residents and attempt duplicate head. | Household persists; history logs old/new area; duplicate residing head rejected. |
| UI-04 | `web/household/index.html` | US-05, US-17, US-18 | Record temporary stay/absence; record birth and head move-out with replacement head; move out or split household. | Active resident list updates; head transitions atomically; split creates target household and preserves prior temp-residency `apartment_code`. |
| UI-05 | `web/fees.html` | US-07, US-08 | Verify default `SERVICE` and `MANAGEMENT` fees; create custom fee; update unit price; check price history; toggle status. | Price bounds enforced (`SERVICE` 2,500–16,500 VND; `MANAGEMENT` >= 7,000 VND); history records old/new prices. |
| UI-06 | `web/invoices.html` | US-09, US-10 | Generate invoices for `YYYY-MM` as `THU_QUY`; record partial payment; record overpayment; void receipt with reason. | Proration matches `area * price * occupied / period`; excess credits `credit_balance_vnd`; void keeps record and reverses balance. |
| UI-07 | `web/contributions.html` | US-19, US-20, US-21 | Create campaign; record contribution receipt; view statistics; export `.xlsx`. | Overlapping name/date rejected; contribution excluded from mandatory debt; `.xlsx` downloads and opens. |
| UI-08 | `web/reports.html` | US-11, US-12 | Filter revenue/debt by period; search accent-insensitive query (`nguyen van`); export CSV. | CSV values match UI totals; accent-insensitive search returns matching records. |
| UI-09 | `web/residency-report.html` | US-06 | Query date range and export `.xlsx` as `BQT`; repeat as `THU_QUY`. | `BQT` downloads valid `.xlsx`; `THU_QUY` receives 403. |
