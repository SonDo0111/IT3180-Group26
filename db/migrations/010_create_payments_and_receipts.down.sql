BEGIN;

UPDATE households h SET credit_balance_vnd = h.credit_balance_vnd
    - COALESCE((SELECT sum(r.excess_vnd) FROM receipts r JOIN invoices i ON i.id=r.invoice_id
                WHERE i.apartment_code=h.apartment_code AND r.voided_at IS NULL), 0)
    + COALESCE((SELECT sum(c.amount_vnd) FROM invoice_credit_applications c
                JOIN invoices i ON i.id=c.invoice_id LEFT JOIN receipts r ON r.id=c.receipt_id
                WHERE i.apartment_code=h.apartment_code AND r.voided_at IS NULL), 0);
DROP VIEW invoice_balances;
DROP TABLE invoice_credit_applications;
DROP TABLE receipts;

COMMIT;
