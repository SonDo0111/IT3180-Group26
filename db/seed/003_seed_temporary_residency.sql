-- ==============================================================================
-- Seed Data for US-05 (Temporary Stay / Temporary Absence)
-- Idempotent: safe to re-run without duplicating rows.
-- ==============================================================================

BEGIN;

INSERT INTO temporary_residency_records (
    resident_id,
    record_type,
    start_date,
    end_date,
    reason,
    permanent_address,
    destination_address,
    recorded_by
)
SELECT r.id,
       'TEMPORARY_ABSENCE',
       DATE '2026-10-01',
       DATE '2026-10-15',
       'Cong tac dai han',
       NULL,
       'Quan 1, TP. Ho Chi Minh',
       'admin'
FROM residents r
WHERE r.cccd = '001185054321'
  AND NOT EXISTS (
      SELECT 1
      FROM temporary_residency_records tr
      WHERE tr.resident_id = r.id
        AND tr.record_type = 'TEMPORARY_ABSENCE'
        AND tr.start_date = DATE '2026-10-01'
        AND tr.end_date = DATE '2026-10-15'
  );

INSERT INTO temporary_residency_records (
    resident_id,
    record_type,
    start_date,
    end_date,
    reason,
    permanent_address,
    destination_address,
    recorded_by
)
SELECT r.id,
       'TEMPORARY_STAY',
       DATE '2026-11-01',
       DATE '2026-12-31',
       'Luu tru ngan han cham soc gia dinh',
       'TP. Hai Duong, Tinh Hai Duong',
       NULL,
       'admin'
FROM residents r
WHERE r.cccd = '001084098765'
  AND NOT EXISTS (
      SELECT 1
      FROM temporary_residency_records tr
      WHERE tr.resident_id = r.id
        AND tr.record_type = 'TEMPORARY_STAY'
        AND tr.start_date = DATE '2026-11-01'
        AND tr.end_date = DATE '2026-12-31'
  );

COMMIT;
