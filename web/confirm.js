function askConfirmation(message) {
    const dialog = document.createElement("dialog");
    dialog.className = "confirmation";
    dialog.setAttribute("aria-labelledby", "confirmation-text");
    dialog.innerHTML = `<form method="dialog">
        <p id="confirmation-text"></p>
        <button class="btn btn-secondary ghost" value="cancel" autofocus>Hủy</button>
        <button class="btn btn-primary" value="yes">Xác nhận</button>
    </form>`;
    dialog.querySelector("p").textContent = message;
    document.body.append(dialog);
    return new Promise((resolve) => {
        dialog.addEventListener("close", () => {
            dialog.remove();
            resolve(dialog.returnValue === "yes");
        }, { once: true });
        dialog.showModal();
    });
}
