# UML & Database Diagrams

## Index

| Type | Source | Rendered | Scope |
| --- | --- | --- | --- |
| Use Case | [usecase/usecase-system.puml](usecase/usecase-system.puml) | [SVG](usecase/usecase-system.svg) / [PNG](usecase/usecase-system.png) | Actors (`BQT`, `THU_QUY`, `Cơ quan chức năng`), 19 implemented US across 5 Epics |
| Activity | [activity/us01-login-activity.puml](activity/us01-login-activity.puml) | [SVG](activity/us01-login-activity.svg) / [PNG](activity/us01-login-activity.png) | US-01 Login, lockout, lazy unlock, session |
| Activity | [activity/us09-us10-billing-payment-activity.puml](activity/us09-us10-billing-payment-activity.puml) | [SVG](activity/us09-us10-billing-payment-activity.svg) / [PNG](activity/us09-us10-billing-payment-activity.png) | US-09 Prorated billing, US-10 payment, credit carryover, receipt void |
| Activity | [activity/us03-us17-us18-household-lifecycle-activity.puml](activity/us03-us17-us18-household-lifecycle-activity.puml) | [SVG](activity/us03-us17-us18-household-lifecycle-activity.svg) / [PNG](activity/us03-us17-us18-household-lifecycle-activity.png) | US-03/17/18 Birth, move-out, death, head transition, household split |
| Sequence | [sequence/us01-login-sequence.puml](sequence/us01-login-sequence.puml) | [SVG](sequence/us01-login-sequence.svg) / [PNG](sequence/us01-login-sequence.png) | US-01 Login & session flow |
| Sequence | [sequence/us10-payment-void-sequence.puml](sequence/us10-payment-void-sequence.puml) | [SVG](sequence/us10-payment-void-sequence.svg) / [PNG](sequence/us10-payment-void-sequence.png) | US-10 Payment recording & atomic receipt void |
| Sequence | [sequence/us11-us12-lookup-report-sequence.puml](sequence/us11-us12-lookup-report-sequence.puml) | [SVG](sequence/us11-us12-lookup-report-sequence.svg) / [PNG](sequence/us11-us12-lookup-report-sequence.png) | US-12 CSV export & US-06 residency XLSX export |
| Class | [class/class-domain-overview.puml](class/class-domain-overview.puml) | [SVG](class/class-domain-overview.svg) / [PNG](class/class-domain-overview.png) | Services, controllers, repository interfaces, implementations |
| Component | [component/component-architecture.puml](component/component-architecture.puml) | [SVG](component/component-architecture.svg) / [PNG](component/component-architecture.png) | Web assets, `apartment_server`, `apartment_core`, PostgreSQL 17 |
| Deployment | [deployment/deployment-architecture.puml](deployment/deployment-architecture.puml) | [SVG](deployment/deployment-architecture.svg) / [PNG](deployment/deployment-architecture.png) | Browser, Crow HTTP (`:8080`), Docker PostgreSQL (`:5432`), `migrate`, CI |
| Database ERD | [erd/database-erd.puml](erd/database-erd.puml) | [SVG](erd/database-erd.svg) / [PNG](erd/database-erd.png) | 18 tables (`db/migrations/001..013`), `invoice_balances` view, trigger |

## Render

```bash
plantuml -tsvg docs/diagrams/*/*.puml
plantuml -tpng docs/diagrams/*/*.puml
```
