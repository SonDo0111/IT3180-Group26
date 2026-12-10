BEGIN;

CREATE TABLE receipts (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    invoice_id BIGINT NOT NULL REFERENCES invoices(id),
    request_id UUID NOT NULL,
    amount_vnd BIGINT NOT NULL CHECK (amount_vnd > 0),
    applied_vnd BIGINT NOT NULL CHECK (applied_vnd > 0 AND applied_vnd <= amount_vnd),
    excess_vnd BIGINT GENERATED ALWAYS AS (amount_vnd - applied_vnd) STORED,
    recorded_by TEXT NOT NULL,
    recorded_at TIMESTAMPTZ NOT NULL DEFAULT clock_timestamp(),
    voided_by TEXT,
    voided_at TIMESTAMPTZ,
    void_reason TEXT,
    UNIQUE (invoice_id, request_id),
    CHECK ((voided_at IS NULL AND voided_by IS NULL AND void_reason IS NULL)
        OR (voided_at IS NOT NULL AND voided_by IS NOT NULL
            AND void_reason IS NOT NULL AND btrim(void_reason) <> ''))
);

CREATE TABLE invoice_credit_applications (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    invoice_id BIGINT NOT NULL REFERENCES invoices(id),
    receipt_id BIGINT REFERENCES receipts(id),
    amount_vnd BIGINT NOT NULL CHECK (amount_vnd > 0)
);

CREATE INDEX idx_credit_invoice ON invoice_credit_applications(invoice_id);
CREATE INDEX idx_credit_receipt ON invoice_credit_applications(receipt_id);

-- Giữ các bản ghi gốc sau khi hủy. Số đã nộp và số dư sử dụng chỉ tính biên lai còn hiệu lực.
CREATE VIEW invoice_balances AS
SELECT tally.*, GREATEST(0, total_vnd - paid_vnd - credit_vnd) AS outstanding_vnd,
       CASE WHEN total_vnd <= paid_vnd + credit_vnd THEN 'PAID'
            WHEN paid_vnd + credit_vnd > 0 THEN 'PARTIAL' ELSE 'UNPAID' END AS payment_status
FROM (
    SELECT i.*,
           COALESCE((SELECT sum(r.applied_vnd) FROM receipts r
                     WHERE r.invoice_id=i.id AND r.voided_at IS NULL),0)::bigint AS paid_vnd,
           COALESCE((SELECT sum(c.amount_vnd) FROM invoice_credit_applications c
                     LEFT JOIN receipts r ON r.id=c.receipt_id
                     WHERE c.invoice_id=i.id AND r.voided_at IS NULL),0)::bigint AS credit_vnd
    FROM invoices i
) tally;

COMMIT;
