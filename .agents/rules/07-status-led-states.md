# Rule: Physical Status LED Feedback for New Features

Whenever a new feature introduces a gateway condition, hardware fault, mode transition, or user-actionable event that should inform the user physically on the ESP32, add or update a status LED indication in `led_manager`.

---

## 1. Choose State vs. Transient Overlay
*   **Persistent State (`led_state_t`)**: Use for ongoing or modal conditions (e.g. hardware error, OTA update, setup/pairing mode, active prompt, new equipment alert) and assign it an explicit priority slot in `led_resolve_state()`.
*   **Transient Overlay (`led_overlay_t`)**: Use for short one-shot feedback (1–4 s confirmation flash, error flash, or identify sequence) that automatically returns to the active base state.

---

## 2. Mandatory Checklist When Adding a New LED State or Overlay
Adding physical LED feedback is incomplete without updating all four layers:

1.  **Firmware (`include/led_manager.h`, `src/led_manager.c`, and triggering module)**:
    *   Add the enum entry (`led_state_t` or `led_overlay_t`), any lightweight input flag in `led_system_inputs_t`, and string mapping in `led_state_to_str()`.
    *   Place the condition at the appropriate priority in `led_resolve_state()` (higher urgency above lower urgency; critical errors remain highest).
    *   Implement rendering in `led_compute_frame()` with **zero heap allocation**, providing **both**:
        *   A distinct **RGB color + animation pattern** (for `rgb_pwm` and `ws2812`), and
        *   A distinguishable **single-color blink/pulse pattern** (for `onboard`).
    *   Use lightweight stack-safe getters when polling state (never copy large structs onto `led_status_task`'s stack) and call `led_manager_notify_state_change()` or `led_manager_trigger_overlay()` on state transitions.
2.  **Web UI (`web/index.html`, `web/app.js` → `src/web_page.h`)**:
    *   Add the state label to `LED_STATE_LABELS` in `web/app.js`.
    *   Update the priority-ordered **Device State Color & Blink Legend** table in Tab `07 ESP Config` (`web/index.html`).
    *   Regenerate `src/web_page.h` with `python3 tools/build_web.py`.
3.  **Documentation (`README.md`)**:
    *   Update the **Status LED Indicators** table (and transient overlays list, if applicable) in `README.md` to match the exact priority, RGB color/pattern, and onboard pattern.
4.  **Unit Tests (`test/test_native/test_parser.c`)**:
    *   Extend the LED unit tests to verify the new state's priority precedence in `led_resolve_state()` and rendered output in `led_compute_frame()`.
