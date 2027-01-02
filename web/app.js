"use strict";

(() => {
    // -------------------------------------------------------------------------
    // 1. DOM references (looked up once)
    // -------------------------------------------------------------------------
    const $ = (id) => document.getElementById(id);
    const el = {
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
        sessionRoleBadge: $("session-role-badge"),
        logoutBtn: $("logout-btn"),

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
        issuedExpiresAt: $("issued-expires-at"),
        copyCodeBtn: $("copy-code-btn"),
    };

    let lastIssuedRawCode = "";

    // Same-browser cross-tab sync (instant sign-out / sign-in propagation)
    const authChannel =
        typeof BroadcastChannel === "function" ? new BroadcastChannel("bluemoon-auth") : null;

    function notifyOtherTabs(type, message = "") {
        if (authChannel) {
            authChannel.postMessage({ type, message });
        }
    }

    // -------------------------------------------------------------------------
    // 2. Small UI helpers (always textContent, never innerHTML -> XSS-safe)
    // -------------------------------------------------------------------------
    function showMessage(node, kind, text) {
        const prefix = node === el.globalBanner ? "banner" : "alert";
        node.className = `${prefix} ${prefix}-${kind}`;
        node.textContent = text;
    }

    function clearMessage(node) {
        const prefix = node === el.globalBanner ? "banner" : "alert";
        node.className = `${prefix} hidden`;
        node.textContent = "";
    }

    function setBusy(button, busy, busyLabel) {
        if (busy) {
            button.dataset.idleLabel = button.textContent;
            button.textContent = busyLabel;
            button.disabled = true;
        } else {
            button.textContent = button.dataset.idleLabel || button.textContent;
            button.disabled = false;
        }
    }

    function applyRoleBadge(badgeNode, role) {
        if (role === "BQT") {
            badgeNode.textContent = "BQT · Building Board";
            badgeNode.className = "badge badge-bqt";
        } else {
            badgeNode.textContent = "THU_QUY · Treasurer";
            badgeNode.className = "badge badge-thuquy";
        }
    }

    function formatCodeForHumans(code) {
        const clean = String(code || "").trim();
        return clean.length === 8 ? `${clean.slice(0, 4)}-${clean.slice(4)}` : clean;
    }

    // -------------------------------------------------------------------------
    // 3. One fetch wrapper for our same-origin JSON API
    // -------------------------------------------------------------------------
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
                    message: "Cannot reach the server. Check that apartment_server is running.",
                },
            };
        }

        let payload;
        try {
            payload = await response.json();
        } catch (_parseErr) {
            payload = {
                success: false,
                message: `Unexpected server response (HTTP ${response.status}).`,
            };
        }
        return { ok: response.ok, status: response.status, payload };
    }

    // -------------------------------------------------------------------------
    // 4. View transitions
    // -------------------------------------------------------------------------
    function switchAuthTab(tabName) {
        const isLogin = tabName === "login";
        el.tabLogin.classList.toggle("active", isLogin);
        el.tabLogin.setAttribute("aria-selected", String(isLogin));
        el.tabRegister.classList.toggle("active", !isLogin);
        el.tabRegister.setAttribute("aria-selected", String(!isLogin));

        el.loginPanel.classList.toggle("hidden", !isLogin);
        el.registerPanel.classList.toggle("hidden", isLogin);
        clearMessage(el.loginAlert);
        clearMessage(el.registerAlert);
    }

    function showAuthView(prefillUsername = "") {
        el.loadingView.classList.add("hidden");
        el.dashboardView.classList.add("hidden");
        el.authView.classList.remove("hidden");

        // Wipe sensitive state when leaving the dashboard
        el.changePwForm.reset();
        clearMessage(el.pwAlert);
        clearMessage(el.codeAlert);
        el.issuedCodeBox.classList.add("hidden");
        lastIssuedRawCode = "";

        if (prefillUsername) {
            el.loginUsername.value = prefillUsername;
            el.loginPassword.value = "";
            el.loginPassword.focus();
        }
    }

    function showDashboardView(session) {
        el.loadingView.classList.add("hidden");
        el.authView.classList.add("hidden");
        el.dashboardView.classList.remove("hidden");
        clearMessage(el.globalBanner);

        el.sessionUsername.textContent = session.username;
        applyRoleBadge(el.sessionRoleBadge, session.role);

        // UX only: hide BQT tools from other roles (backend still enforces 403)
        el.bqtCodeCard.classList.toggle("hidden", session.role !== "BQT");
    }

    function kickToLogin(kind, message) {
        switchAuthTab("login");
        showAuthView();
        showMessage(el.loginAlert, kind, message);
    }

    // -------------------------------------------------------------------------
    // 5. Health + session bootstrap
    // -------------------------------------------------------------------------
    async function refreshHealth() {
        const res = await apiRequest("/health");
        if (res.ok && res.payload && res.payload.success) {
            el.healthPill.className = "health-pill health-ok";
            el.healthText.textContent = "Server & DB online";
        } else {
            el.healthPill.className = "health-pill health-down";
            el.healthText.textContent =
                (res.payload && res.payload.message) || "Database unavailable";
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

    // -------------------------------------------------------------------------
    // 6. Event handlers
    // -------------------------------------------------------------------------
    el.tabLogin.addEventListener("click", () => switchAuthTab("login"));
    el.tabRegister.addEventListener("click", () => switchAuthTab("register"));

    document.querySelectorAll(".toggle-pw").forEach((btn) => {
        btn.addEventListener("click", () => {
            const target = $(btn.dataset.target);
            if (!target) {
                return;
            }
            const revealing = target.type === "password";
            target.type = revealing ? "text" : "password";
            btn.textContent = revealing ? "Hide" : "Show";
            btn.setAttribute("aria-label", revealing ? "Hide password" : "Show password");
        });
    });

    // POST /api/auth/login
    el.loginForm.addEventListener("submit", async (event) => {
        event.preventDefault();
        clearMessage(el.loginAlert);
        clearMessage(el.globalBanner);

        const username = el.loginUsername.value.trim();
        const password = el.loginPassword.value;
        if (!username || !password) {
            showMessage(el.loginAlert, "error", "Please enter both username and password.");
            return;
        }

        setBusy(el.loginSubmit, true, "Signing in...");
        const res = await apiRequest("/api/auth/login", {
            method: "POST",
            body: { username, password },
        });
        setBusy(el.loginSubmit, false);

        if (res.ok && res.payload.success && res.payload.data) {
            el.loginForm.reset();
            showDashboardView(res.payload.data);
            notifyOtherTabs("logged-in");
            return;
        }

        const msg = res.payload.message || "Sign in failed.";
        if (res.status === 423) {
            const lockedUntil = res.payload.data && res.payload.data.locked_until;
            showMessage(
                el.loginAlert,
                "warn",
                lockedUntil ? `${msg} Locked until ${lockedUntil}.` : msg
            );
        } else {
            showMessage(el.loginAlert, "error", msg);
        }
    });

    // POST /api/auth/register
    el.registerForm.addEventListener("submit", async (event) => {
        event.preventDefault();
        clearMessage(el.registerAlert);
        clearMessage(el.globalBanner);

        const formData = new FormData(el.registerForm);
        const field = (name) => String(formData.get(name) || "");
        const body = {
            role: field("role"),
            code: field("code").trim(),
            full_name: field("full_name").trim(),
            username: field("username").trim(),
            phone: field("phone").trim(),
            password: field("password"),
            confirmation: field("confirmation"),
        };

        if (body.password !== body.confirmation) {
            showMessage(el.registerAlert, "error", "Password confirmation does not match.");
            return;
        }

        setBusy(el.registerSubmit, true, "Creating account...");
        const res = await apiRequest("/api/auth/register", { method: "POST", body });
        setBusy(el.registerSubmit, false);

        if (res.status === 201 && res.payload.success) {
            const createdUsername = body.username;
            el.registerForm.reset();
            switchAuthTab("login");
            showAuthView(createdUsername);
            showMessage(
                el.loginAlert,
                "ok",
                "Account created! Sign in with your new username and password."
            );
            return;
        }
        showMessage(el.registerAlert, "error", res.payload.message || "Registration failed.");
    });

    // POST /api/auth/logout
    el.logoutBtn.addEventListener("click", async () => {
        setBusy(el.logoutBtn, true, "Signing out...");
        const res = await apiRequest("/api/auth/logout", { method: "POST" });
        setBusy(el.logoutBtn, false);

        if (res.status >= 500 || res.status === 0) {
            showMessage(
                el.globalBanner,
                "error",
                res.payload.message || "Could not sign out right now. Please try again."
            );
            return;
        }

        kickToLogin("ok", "You have been signed out.");
        notifyOtherTabs("logged-out", "You were signed out in another tab.");
    });

    // POST /api/auth/change-password
    el.changePwForm.addEventListener("submit", async (event) => {
        event.preventDefault();
        clearMessage(el.pwAlert);

        const formData = new FormData(el.changePwForm);
        const field = (name) => String(formData.get(name) || "");
        const body = {
            old_password: field("old_password"),
            new_password: field("new_password"),
            confirmation: field("confirmation"),
        };

        if (!body.old_password || !body.new_password || !body.confirmation) {
            showMessage(el.pwAlert, "error", "Please fill in all password fields.");
            return;
        }
        if (body.new_password !== body.confirmation) {
            showMessage(el.pwAlert, "error", "New password confirmation does not match.");
            return;
        }

        setBusy(el.pwSubmit, true, "Updating...");
        const res = await apiRequest("/api/auth/change-password", { method: "POST", body });
        setBusy(el.pwSubmit, false);

        if (res.ok && res.payload.success) {
            kickToLogin("ok", "Password updated. Please sign in again with your new password.");
            notifyOtherTabs(
                "logged-out",
                "Your password was changed in another tab. Please sign in again."
            );
            return;
        }
        if (res.status === 401) {
            kickToLogin("warn", "Your session expired. Please sign in again.");
            return;
        }
        showMessage(
            el.pwAlert,
            res.status === 429 ? "warn" : "error",
            res.payload.message || "Could not update password."
        );
    });

    // POST /api/auth/registration-codes (BQT only)
    el.issueCodeForm.addEventListener("submit", async (event) => {
        event.preventDefault();
        clearMessage(el.codeAlert);

        setBusy(el.issueSubmit, true, "Generating...");
        const res = await apiRequest("/api/auth/registration-codes", {
            method: "POST",
            body: { role: el.issueRole.value },
        });
        setBusy(el.issueSubmit, false);

        if (res.status === 201 && res.payload.success && res.payload.data) {
            const { code, role, expires_at: expiresAt } = res.payload.data;
            lastIssuedRawCode = code;
            el.issuedCodeValue.textContent = formatCodeForHumans(code);
            applyRoleBadge(el.issuedRoleBadge, role);
            el.issuedExpiresAt.textContent = expiresAt;
            el.copyCodeBtn.textContent = "Copy";
            el.issuedCodeBox.classList.remove("hidden");
            return;
        }
        if (res.status === 401) {
            kickToLogin("warn", "Your session expired. Please sign in again.");
            return;
        }
        showMessage(el.codeAlert, "error", res.payload.message || "Could not generate code.");
    });

    el.copyCodeBtn.addEventListener("click", async () => {
        if (!lastIssuedRawCode) {
            return;
        }
        try {
            await navigator.clipboard.writeText(lastIssuedRawCode);
            el.copyCodeBtn.textContent = "Copied!";
            window.setTimeout(() => {
                el.copyCodeBtn.textContent = "Copy";
            }, 2000);
        } catch (_clipboardErr) {
            showMessage(el.codeAlert, "warn", "Clipboard access blocked — select and copy manually.");
        }
    });

    // -------------------------------------------------------------------------
    // 7. Cross-tab and tab-focus session sync
    // -------------------------------------------------------------------------
    if (authChannel) {
        authChannel.addEventListener("message", (event) => {
            const { type, message } = event.data || {};
            const onDashboard = !el.dashboardView.classList.contains("hidden");
            if (type === "logged-out" && onDashboard) {
                kickToLogin("warn", message || "Your session ended in another tab. Please sign in again.");
            } else if (type === "logged-in" && !onDashboard) {
                bootstrapSession();
            }
        });
    }

    document.addEventListener("visibilitychange", async () => {
        if (
            document.visibilityState !== "visible" ||
            el.dashboardView.classList.contains("hidden")
        ) {
            return;
        }
        const res = await apiRequest("/api/auth/me");
        if (res.status === 401) {
            kickToLogin("warn", "Your session expired or was signed out. Please sign in again.");
        }
    });

    // -------------------------------------------------------------------------
    // 8. Boot
    // -------------------------------------------------------------------------
    refreshHealth();
    bootstrapSession();
})();
