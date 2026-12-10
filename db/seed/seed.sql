-- ==============================================================================
-- Master Seed Entrypoint for IT3180 Apartment Management System
-- Run:
--   psql -U app_user -d apartment_db -f db/seed/seed.sql
-- ==============================================================================

\ir 001_seed_accounts.sql
\ir 002_seed_households.sql
\ir 003_seed_temporary_residency.sql
\ir 004_seed_resident_lifecycle_events.sql
