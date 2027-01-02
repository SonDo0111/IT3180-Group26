-- ==============================================================================
-- Seed Data for US-03 & US-04 (Households & Residents)
-- Idempotent: safe to re-run without duplicating rows.
-- ==============================================================================

BEGIN;

INSERT INTO households (
    apartment_code,
    floor,
    area_m2,
    head_name,
    phone_number,
    move_in_date,
    status,
    credit_balance_vnd
)
VALUES
    ('1205', 12, 75.00, 'Nguyễn Văn An', '0901234567', '2025-02-01', 'ACTIVE', 0),
    ('1502', 15, 90.00, 'Trần Thị Bình', '0912345678', '2025-01-10', 'ACTIVE', 200000),
    ('0803', 8,  65.50, 'Lê Minh Cường', '0987654321', '2024-06-15', 'ACTIVE', 0)
ON CONFLICT (apartment_code) DO NOTHING;

-- Nhan khau cho ho 1205 & 1502 (gom ca tre em < 14 tuoi de trong CCCD)
INSERT INTO residents (
    apartment_code,
    full_name,
    birth_date,
    gender,
    relation_to_head,
    cccd,
    status
)
VALUES
    ('1205', 'Nguyễn Văn An',   '1982-04-12', 'Nam', 'Chủ hộ', '001082012345', 'RESIDING'),
    ('1205', 'Phạm Thị Lan',    '1985-09-20', 'Nữ',  'Vợ',     '001185054321', 'RESIDING'),
    ('1502', 'Trần Thị Bình',   '1985-05-20', 'Nữ',  'Chủ hộ', '001185012345', 'RESIDING'),
    ('1502', 'Nguyễn Văn Xuân', '1984-03-15', 'Nam', 'Chồng',  '001084098765', 'RESIDING'),
    ('0803', 'Lê Minh Cường',   '1980-02-10', 'Nam', 'Chủ hộ', '001080012345', 'RESIDING')
ON CONFLICT (cccd) WHERE cccd IS NOT NULL DO NOTHING;

INSERT INTO residents (
    apartment_code,
    full_name,
    birth_date,
    gender,
    relation_to_head,
    cccd,
    status
)
SELECT '1502', 'Nguyễn Bảo Nam', '2018-08-12', 'Nam', 'Con', NULL, 'RESIDING'
WHERE NOT EXISTS (
    SELECT 1
    FROM residents
    WHERE apartment_code = '1502'
      AND full_name = 'Nguyễn Bảo Nam'
      AND birth_date = '2018-08-12'
);

INSERT INTO residents (
    apartment_code,
    full_name,
    birth_date,
    gender,
    relation_to_head,
    cccd,
    status
)
SELECT '1502', 'Nguyễn Bảo Châu', '2025-06-15', 'Nữ', 'Con', NULL, 'RESIDING'
WHERE NOT EXISTS (
    SELECT 1
    FROM residents
    WHERE apartment_code = '1502'
      AND full_name = 'Nguyễn Bảo Châu'
      AND birth_date = '2025-06-15'
);

COMMIT;
