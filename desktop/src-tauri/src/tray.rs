use tauri::{
    menu::{MenuBuilder, MenuItemBuilder},
    tray::{MouseButton, MouseButtonState, TrayIconBuilder, TrayIconEvent},
    AppHandle, Emitter, Manager, Runtime,
};

pub fn build_tray<R: Runtime>(app: &AppHandle<R>) -> tauri::Result<()> {
    let dashboard = MenuItemBuilder::with_id("dashboard", "Dashboard").build(app)?;
    let stop_server = MenuItemBuilder::with_id("stop_server", "Stop Server").build(app)?;
    let start_server = MenuItemBuilder::with_id("start_server", "Start Server").build(app)?;
    let preferences = MenuItemBuilder::with_id("preferences", "Preferences...").build(app)?;
    let quit = MenuItemBuilder::with_id("quit", "Quit PressVox").build(app)?;

    let menu = MenuBuilder::new(app)
        .item(&dashboard)
        .separator()
        .item(&stop_server)
        .item(&start_server)
        .separator()
        .item(&preferences)
        .item(&quit)
        .build()?;

    let _tray = TrayIconBuilder::with_id("pressvox-tray")
        .menu(&menu)
        .tooltip("PressVox Desktop")
        .on_menu_event(move |app, event| match event.id().as_ref() {
            "dashboard" => {
                if let Some(window) = app.get_webview_window("main") {
                    let _ = window.show();
                    let _ = window.set_focus();
                }
            }
            "stop_server" => {
                let _ = app.emit("server-stop", ());
            }
            "start_server" => {
                let _ = app.emit("server-start", ());
            }
            "preferences" => {
                if let Some(window) = app.get_webview_window("main") {
                    let _ = window.show();
                    let _ = window.set_focus();
                    let _ = window.emit("navigate", "settings");
                }
            }
            "quit" => {
                let _ = app.emit("server-stop", ());
                std::process::exit(0);
            }
            _ => {}
        })
        .on_tray_icon_event(|tray, event| {
            if let TrayIconEvent::Click {
                button: MouseButton::Left,
                button_state: MouseButtonState::Up,
                ..
            } = event
            {
                let app = tray.app_handle();
                if let Some(window) = app.get_webview_window("main") {
                    let _ = window.show();
                    let _ = window.set_focus();
                }
            }
        })
        .build(app)?;

    Ok(())
}
