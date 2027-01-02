-- ==============================================================================
-- Seed Data for US-17 (Resident Lifecycle Events: Birth, Move-out, Death)
-- Idempotent: safe to re-run without duplicating rows.
-- ==============================================================================

BEGIN;

INSERT INTO resident_lifecycle_events (
    resident_id,
    apartment_code,
    event_type,
    event_date,
    destination_address,
    note,
    recorded_by
)
SELECT r.id,
       r.apartment_code,
       'BIRTH',
       r.birth_date,
       NULL,
       'Ghi nhan khai sinh: ' || r.full_name,
       'admin'
FROM residents r
WHERE r.apartment_code = '1502'
  AND r.full_name = 'Nguyễn Bảo Châu'
  AND NOT EXISTS (
      SELECT 1
      FROM resident_lifecycle_events e
      WHERE e.resident_id = r.id
        AND e.event_type = 'BIRTH'
        AND e.event_date = r.birth_date
  );

COMMIT;
