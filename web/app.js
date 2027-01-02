"use strict";

(() => {
    const $ = (id) => document.getElementById(id);
    const money = new Intl.NumberFormat("vi-VN", {
        style: "currency",
        currency: "VND",
    });

    const el = {
        shellNav: $("shell-nav"),
        shellUser: $("shell-user"),
        shellUsername: $("shell-username"),
        shellRole: $("shell-role"),
        shellLogout: $("shell-logout"),
        healthPill: $("health-pill"),
        healthText: $("health-text"),
        globalBanner: $("global-banner"),

        loadingView: $("loading-view"),
        authView: $("auth-view"),
        dashboardView: $("dashboard-view"),

        tabLogin: $("tab-login"),
        tabRegister: $("tab-register"),
        loginPanel: $("login-panel"),
        registerPanel: $("register-panel"),

        loginAlert: $("login-alert"),
        loginForm: $("login-form"),
        loginUsername: $("login-username"),
        loginPassword: $("login-password"),
        loginSubmit: $("login-submit"),

        registerAlert: $("register-alert"),
        registerForm: $("register-form"),
        registerSubmit: $("register-submit"),

        sessionUsername: $("session-username"),
        sessionFullname: $("session-fullname"),
        sessionRoleBadge: $("session-role-badge"),
        logoutBtn: $("logout-btn"),

        kpiHouseholds: $("kpi-households"),
        kpiHouseholdsSub: $("kpi-households-sub"),
        kpiCollectionRate: $("kpi-collection-rate"),
        kpiCollectionSub: $("kpi-collection-sub"),
        kpiDebt: $("kpi-debt"),
        kpiDebtSub: $("kpi-debt-sub"),
        kpiCampaigns: $("kpi-campaigns"),
        kpiCampaignsSub: $("kpi-campaigns-sub"),
        moduleResidencyCard: $("module-residency-card"),

        profileAlert: $("profile-alert"),
        profileForm: $("profile-form"),
        profileUsername: $("profile-username"),
        profileRole: $("profile-role"),
        profileFullName: $("profile-full-name"),
        profilePhone: $("profile-phone"),
        profileEmail: $("profile-email"),
        profileSubmit: $("profile-submit"),

        pwAlert: $("pw-alert"),
        changePwForm: $("change-pw-form"),
        pwSubmit: $("pw-submit"),

        bqtCodeCard: $("bqt-code-card"),
        codeAlert: $("code-alert"),
        issueCodeForm: $("issue-code-form"),
        issueRole: $("issue-role"),
        issueSubmit: $("issue-submit"),

        issuedCodeBox: $("issued-code-box"),
        issuedRoleBadge: $("issued-role-badge"),
        issuedCodeValue: $("issued-code-value"),
        copyCodeBtn: $("copy-code-btn"),
    };

    let lastIssuedRawCode = "";
    let initialProfile = null;

    const authChannel =
        typeof BroadcastChannel === "function"
            ? new BroadcastChannel("bluemoon-auth")
            : null;

    function notifyOtherTabs(type, message = "") {
        if (authChannel) {
            authChannel.postMessage({ type, message });
        }
    }

    function setVisible(node, visible) {
        if (!node) return;
        node.hidden = !visible;
        node.classList.toggle("hidden", !visible);
    }

    function showMessage(node, kind, text) {
        if (!node) return;
        const prefix = node === el.globalBanner ? "banner" : "alert";
        node.className = `${prefix} ${prefix}-${kind}`;
        node.hidden = false;
        node.textContent = text;
    }

    function clearMessage(node) {
        if (!node) return;
        const prefix = node === el.globalBanner ? "banner" : "alert";
        node.className = `${prefix} hidden`;
        node.hidden = true;
        node.textContent = "";
    }

    function setBusy(button, busy, busyLabel) {
        if (!button) return;
        if (busy) {
            button.dataset.idleLabel = button.textContent;
            button.textContent = busyLabel;
            button.disabled = true;
        } else {
            button.textContent = button.dataset.idleLabel || button.textContent;
            button.disabled = false;
        }
    }

    function roleLabel(role) {
        return role === "BQT" ? "Ban quản trị (BQT)" : "Thủ quỹ (THU_QUY)";
    }

    function applyRoleBadge(badgeNode, role) {
        if (!badgeNode) return;
        if (role === "BQT") {
            badgeNode.textContent = "BQT";
            badgeNode.className = "badge badge-bqt";
        } else {
            badgeNode.textContent = "Thủ quỹ";
            badgeNode.className = "badge badge-thuquy";
        }
    }

    function formatCodeForHumans(code) {
        return String(code || "").trim();
    }

    async function apiRequest(path, { method = "GET", body = null } = {}) {
        const options = { method, credentials: "same-origin", headers: {} };
        if (body !== null) {
            options.headers["Content-Type"] = "application/json";
            options.body = JSON.stringify(body);
        }

        let response;
        try {
            response = await fetch(path, options);
        } catch (_networkErr) {
            return {
                ok: false,
                status: 0,
                payload: {
                    success: false,
                    message:
                        "Không thể kết nối máy chủ. Kiểm tra apartment_server đang chạy.",
                },
            };
        }

        let payload;
        try {
            payload = await response.json();
        } catch (_parseErr) {
            payload = {
                success: false,
                message: `Phản hồi máy chủ không hợp lệ (HTTP ${response.status}).`,
            };
        }
        return { ok: response.ok, status: response.status, payload };
    }

    function renderShellNav(role) {
        if (!el.shellNav) return;
        const links = [
            { href: "/household/index.html", label: "Hộ khẩu" },
            { href: "/fees.html", label: "Khoản thu" },
            { href: "/invoices.html", label: "Thông báo phí" },
            { href: "/reports.html", label: "Báo cáo thu" },
            { href: "/contributions.html", label: "Đóng góp" },
        ];
        if (role === "BQT") {
            links.push({ href: "/residency-report.html", label: "Nhân khẩu" });
        }
        el.shellNav.replaceChildren();
        const home = document.createElement("span");
        home.className = "nav-current";
        home.setAttribute("aria-current", "page");
        home.textContent = "Tổng quan";
        el.shellNav.append(home);
        for (const item of links) {
            const a = document.createElement("a");
            a.href = item.href;
            a.textContent = item.label;
            el.shellNav.append(a);
        }
        setVisible(el.shellNav, true);
    }

    function switchAuthTab(tabName) {
        const isLogin = tabName === "login";
        el.tabLogin.classList.toggle("active", isLogin);
        el.tabLogin.setAttribute("aria-selected", String(isLogin));
        el.tabRegister.classList.toggle("active", !isLogin);
        el.tabRegister.setAttribute("aria-selected", String(!isLogin));

        setVisible(el.loginPanel, isLogin);
        setVisible(el.registerPanel, !isLogin);
        clearMessage(el.loginAlert);
        clearMessage(el.registerAlert);
    }

    function showAuthView(prefillUsername = "") {
        setVisible(el.loadingView, false);
        setVisible(el.dashboardView, false);
        setVisible(el.authView, true);
        setVisible(el.shellNav, false);
        setVisible(el.shellUser, false);

        if (el.changePwForm) el.changePwForm.reset();
        clearMessage(el.pwAlert);
        clearMessage(el.codeAlert);
        clearMessage(el.profileAlert);
        setVisible(el.issuedCodeBox, false);
        lastIssuedRawCode = "";

        if (prefillUsername) {
            el.loginUsername.value = prefillUsername;
            el.loginPassword.value = "";
            el.loginPassword.focus();
        }
    }

    function currentMonthPeriod() {
        const now = new Date();
        return `${now.getFullYear()}-${String(now.getMonth() + 1).padStart(2, "0")}`;
    }

    async function loadProfile() {
        const res = await apiRequest("/api/auth/profile");
        if (res.status === 401) {
            kickToLogin(
                "info",
                "Phiên đăng nhập đã hết hạn. Vui lòng đăng nhập lại.",
            );
            return;
        }
        if (!res.ok || !res.payload?.data) return;
        const p = res.payload.data;
        initialProfile = {
            full_name: p.full_name || "",
            phone: p.phone || "",
            email: p.email || "",
        };
        if (el.sessionFullname) {
            el.sessionFullname.textContent = p.full_name || "";
        }
        if (el.profileUsername) el.profileUsername.value = p.username || "";
        if (el.profileRole) el.profileRole.value = roleLabel(p.role);
        if (el.profileFullName)
            el.profileFullName.value = initialProfile.full_name;
        if (el.profilePhone) el.profilePhone.value = initialProfile.phone;
        if (el.profileEmail) el.profileEmail.value = initialProfile.email;
        if (el.profileSubmit) el.profileSubmit.disabled = true;
    }

    function syncProfileDirty() {
        if (!initialProfile || !el.profileSubmit) return;
        const dirty =
            el.profileFullName.value.trim() !== initialProfile.full_name ||
            el.profilePhone.value.trim() !== initialProfile.phone ||
            el.profileEmail.value.trim() !== initialProfile.email;
        el.profileSubmit.disabled = !dirty;
    }

    async function loadKpis() {
        if (
            !el.kpiHouseholds ||
            !el.kpiCollectionRate ||
            !el.kpiDebt ||
            !el.kpiCampaigns
        ) {
            return;
        }
        const period = currentMonthPeriod();
        const [hhRes, repRes, campRes] = await Promise.all([
            apiRequest("/api/households?status=ACTIVE"),
            apiRequest(
                "/api/reports/summary?period=" + encodeURIComponent(period),
            ),
            apiRequest("/api/contributions/campaigns"),
        ]);

        if (hhRes.ok && Array.isArray(hhRes.payload?.data)) {
            const count = hhRes.payload.data.length;
            el.kpiHouseholds.textContent = String(count);
            el.kpiHouseholdsSub.textContent = "căn hộ đang cư trú";
        } else if (hhRes.status === 404) {
            el.kpiHouseholds.textContent = "0";
            el.kpiHouseholdsSub.textContent = "Chưa có dữ liệu";
        } else {
            el.kpiHouseholds.textContent = "—";
            el.kpiHouseholdsSub.textContent = "Không tải được";
        }

        if (repRes.ok && repRes.payload?.data) {
            const r = repRes.payload.data;
            el.kpiCollectionRate.textContent = `${Number(r.collection_rate || 0).toLocaleString("vi-VN", { maximumFractionDigits: 1 })}%`;
            el.kpiCollectionSub.textContent = `${money.format(r.collected_vnd || 0)} / ${money.format(r.due_vnd || 0)}`;
            const debtTotal = (r.debts || []).reduce(
                (sum, d) => sum + Number(d.outstanding_vnd || 0),
                0,
            );
            el.kpiDebt.textContent = money.format(debtTotal);
            el.kpiDebtSub.textContent = `${(r.debts || []).length} hộ còn nợ · ${period}`;
        } else {
            el.kpiCollectionRate.textContent = "—";
            el.kpiCollectionSub.textContent = `Chưa có kỳ ${period}`;
            el.kpiDebt.textContent = "—";
            el.kpiDebtSub.textContent = `Chưa có kỳ ${period}`;
        }

        if (campRes.ok && Array.isArray(campRes.payload?.data)) {
            const openCount = campRes.payload.data.filter((c) => c.open).length;
            const totalVnd = campRes.payload.data.reduce(
                (sum, c) => sum + Number(c.total_vnd || 0),
                0,
            );
            el.kpiCampaigns.textContent = `${openCount} đang mở`;
            el.kpiCampaignsSub.textContent = `Tổng ${money.format(totalVnd)}`;
        } else {
            el.kpiCampaigns.textContent = "—";
            el.kpiCampaignsSub.textContent = "Không tải được";
        }
    }

    function showDashboardView(session) {
        setVisible(el.loadingView, false);
        setVisible(el.authView, false);
        setVisible(el.dashboardView, true);
        clearMessage(el.globalBanner);

        el.sessionUsername.textContent = session.username;
        applyRoleBadge(el.sessionRoleBadge, session.role);

        if (el.shellUsername) el.shellUsername.textContent = session.username;
        applyRoleBadge(el.shellRole, session.role);
        setVisible(el.shellUser, true);
        renderShellNav(session.role);

        const isBqt = session.role === "BQT";
        setVisible(el.bqtCodeCard, isBqt);
        setVisible(el.moduleResidencyCard, isBqt);

        loadProfile();
        loadKpis();
    }

    function kickToLogin(kind, message) {
        switchAuthTab("login");
        showAuthView();
        showMessage(el.loginAlert, kind, message);
    }

    async function refreshHealth() {
        const res = await apiRequest("/api/health");
        if (res.ok && res.payload && res.payload.success) {
            el.healthPill.className = "health-pill health-ok";
            el.healthText.textContent = "Sẵn sàng";
        } else {
            el.healthPill.className = "health-pill health-down";
            el.healthText.textContent = "Lỗi CSDL";
        }
    }

    async function bootstrapSession() {
        const res = await apiRequest("/api/auth/me");
        if (res.ok && res.payload && res.payload.success && res.payload.data) {
            showDashboardView(res.payload.data);
        } else {
            switchAuthTab("login");
            showAuthView();
        }
    }

    async function performLogout(triggerButton) {
        setBusy(triggerButton, true, "Đang đăng xuất...");
        let res;
        try {
            res = await apiRequest("/api/auth/logout", { method: "POST" });
        } finally {
            setBusy(triggerButton, false);
        }
        if (!res.ok && res.status !== 401) {
            showMessage(
                el.globalBanner,
                "error",
                res.payload?.message ||
                    "Không thể đăng xuất. Vui lòng thử lại.",
            );
            return;
        }
        notifyOtherTabs("logout", "Bạn đã đăng xuất từ tab khác.");
        kickToLogin("info", "Đã đăng xuất thành công.");
    }

    // Event bindings
    el.tabLogin.addEventListener("click", () => switchAuthTab("login"));
    el.tabRegister.addEventListener("click", () => switchAuthTab("register"));

    document.querySelectorAll(".toggle-pw").forEach((btn) => {
        btn.addEventListener("click", () => {
            const target = $(btn.dataset.target);
            if (!target) return;
            const revealing = target.type === "password";
            target.type = revealing ? "text" : "password";
            btn.textContent = revealing ? "Ẩn" : "Hiện";
            btn.setAttribute(
                "aria-label",
                revealing ? "Ẩn mật khẩu" : "Hiện mật khẩu",
            );
        });
    });

    el.loginForm.addEventListener("submit", async (event) => {
        event.preventDefault();
        clearMessage(el.loginAlert);
        clearMessage(el.globalBanner);

        const username = el.loginUsername.value.trim();
        const password = el.loginPassword.value;
        if (!username || !password) {
            showMessage(
                el.loginAlert,
                "error",
                "Vui lòng nhập đầy đủ tên đăng nhập và mật khẩu.",
            );
            return;
        }

        setBusy(el.loginSubmit, true, "Đang đăng nhập...");
        const res = await apiRequest("/api/auth/login", {
            method: "POST",
            body: { username, password },
        });
        setBusy(el.loginSubmit, false);

        if (res.ok && res.payload?.data) {
            el.loginForm.reset();
            notifyOtherTabs("login");
            showDashboardView(res.payload.data);
        } else {
            showMessage(
                el.loginAlert,
                "error",
                res.payload?.message || "Đăng nhập thất bại.",
            );
        }
    });

    el.registerForm.addEventListener("submit", async (event) => {
        event.preventDefault();
        clearMessage(el.registerAlert);

        const data = Object.fromEntries(new FormData(el.registerForm));
        if (data.password !== data.confirmation) {
            showMessage(
                el.registerAlert,
                "error",
                "Mật khẩu xác nhận không khớp.",
            );
            return;
        }

        setBusy(el.registerSubmit, true, "Đang đăng ký...");
        const res = await apiRequest("/api/auth/register", {
            method: "POST",
            body: {
                role: data.role,
                code: String(data.code || "").trim(),
                full_name: String(data.full_name || "").trim(),
                username: String(data.username || "").trim(),
                phone: String(data.phone || "").trim(),
                password: data.password,
                confirmation: data.confirmation,
            },
        });
        setBusy(el.registerSubmit, false);

        if (res.ok) {
            const registeredUsername = String(data.username || "").trim();
            el.registerForm.reset();
            switchAuthTab("login");
            showAuthView(registeredUsername);
            showMessage(
                el.loginAlert,
                "success",
                res.payload?.message ||
                    "Đăng ký thành công. Vui lòng đăng nhập.",
            );
        } else {
            showMessage(
                el.registerAlert,
                "error",
                res.payload?.message || "Đăng ký thất bại.",
            );
        }
    });

    if (el.logoutBtn)
        el.logoutBtn.addEventListener("click", () =>
            performLogout(el.logoutBtn),
        );
    if (el.shellLogout)
        el.shellLogout.addEventListener("click", () =>
            performLogout(el.shellLogout),
        );

    if (el.profileForm) {
        [el.profileFullName, el.profilePhone, el.profileEmail].forEach(
            (input) => {
                if (input) input.addEventListener("input", syncProfileDirty);
            },
        );
        el.profileForm.addEventListener("submit", async (event) => {
            event.preventDefault();
            clearMessage(el.profileAlert);
            setBusy(el.profileSubmit, true, "Đang lưu...");
            const res = await apiRequest("/api/auth/profile", {
                method: "PUT",
                body: {
                    full_name: el.profileFullName.value.trim(),
                    phone: el.profilePhone.value.trim(),
                    email: el.profileEmail.value.trim(),
                },
            });
            setBusy(el.profileSubmit, false);
            if (res.status === 401) {
                kickToLogin("info", "Phiên đăng nhập đã hết hạn.");
                return;
            }
            if (res.ok) {
                showMessage(
                    el.profileAlert,
                    "success",
                    res.payload?.message || "Đã cập nhật thông tin cá nhân.",
                );
                await loadProfile();
            } else {
                showMessage(
                    el.profileAlert,
                    "error",
                    res.payload?.message || "Không thể cập nhật thông tin.",
                );
            }
        });
    }

    if (el.changePwForm) {
        el.changePwForm.addEventListener("submit", async (event) => {
            event.preventDefault();
            clearMessage(el.pwAlert);
            const data = Object.fromEntries(new FormData(el.changePwForm));
            if (data.new_password !== data.confirmation) {
                showMessage(
                    el.pwAlert,
                    "error",
                    "Mật khẩu xác nhận không khớp.",
                );
                return;
            }
            setBusy(el.pwSubmit, true, "Đang cập nhật...");
            const res = await apiRequest("/api/auth/change-password", {
                method: "POST",
                body: {
                    old_password: data.old_password,
                    new_password: data.new_password,
                    confirmation: data.confirmation,
                },
            });
            setBusy(el.pwSubmit, false);
            if (res.status === 401) {
                kickToLogin("info", "Phiên đăng nhập đã hết hạn.");
                return;
            }
            if (res.ok) {
                el.changePwForm.reset();
                showMessage(
                    el.pwAlert,
                    "success",
                    res.payload?.message || "Đổi mật khẩu thành công.",
                );
            } else {
                showMessage(
                    el.pwAlert,
                    "error",
                    res.payload?.message || "Đổi mật khẩu thất bại.",
                );
            }
        });
    }

    if (el.issueCodeForm) {
        el.issueCodeForm.addEventListener("submit", async (event) => {
            event.preventDefault();
            clearMessage(el.codeAlert);
            setBusy(el.issueSubmit, true, "Đang tạo mã...");
            const res = await apiRequest("/api/auth/registration-codes", {
                method: "POST",
                body: { role: el.issueRole.value },
            });
            setBusy(el.issueSubmit, false);
            if (res.status === 401) {
                kickToLogin("info", "Phiên đăng nhập đã hết hạn.");
                return;
            }
            if (res.ok && res.payload?.data?.code) {
                lastIssuedRawCode = res.payload.data.code;
                applyRoleBadge(
                    el.issuedRoleBadge,
                    res.payload.data.role || el.issueRole.value,
                );
                el.issuedCodeValue.textContent =
                    formatCodeForHumans(lastIssuedRawCode);
                setVisible(el.issuedCodeBox, true);
                showMessage(
                    el.codeAlert,
                    "success",
                    res.payload?.message || "Đã tạo mã đăng ký.",
                );
            } else {
                showMessage(
                    el.codeAlert,
                    "error",
                    res.payload?.message || "Không thể tạo mã.",
                );
            }
        });
    }

    if (el.copyCodeBtn) {
        el.copyCodeBtn.addEventListener("click", async () => {
            if (!lastIssuedRawCode) return;
            try {
                await navigator.clipboard.writeText(lastIssuedRawCode);
                showMessage(el.codeAlert, "success", "Đã sao chép mã đăng ký.");
            } catch (_err) {
                showMessage(
                    el.codeAlert,
                    "info",
                    `Mã đăng ký: ${lastIssuedRawCode}`,
                );
            }
        });
    }

    if (authChannel) {
        authChannel.addEventListener("message", (event) => {
            const { type, message } = event.data || {};
            if (type === "logout") {
                kickToLogin("info", message || "Bạn đã đăng xuất.");
            } else if (type === "login") {
                bootstrapSession();
            }
        });
    }

    refreshHealth();
    bootstrapSession();
})();
