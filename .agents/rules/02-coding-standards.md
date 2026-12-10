# Rule: Coding Standards & Error Handling

This rule enforces coding standards, error handling, thread safety, and logging idioms across the codebase.

---

## 1. ESP-IDF Idioms & Error Checking
*   Return `esp_err_t` on all fallible functions.
*   Check startup and critical initializations with `ESP_ERROR_CHECK()`.
*   Handle runtime failures gracefully (reconnect backoff, packet dropping with warning, state reset).

---

## 2. Structured Logging
*   Define a unique tag per module:
    ```c
    static const char *TAG = "MODULE_NAME";
    ```
*   Use ESP-IDF log macros: `ESP_LOGI`, `ESP_LOGW`, `ESP_LOGE`, `ESP_LOGD`.
*   **Rule**: NEVER use raw `printf()` in production firmware.

---

## 3. Thread Safety & Synchronization
*   Shared data structures between tasks must be protected by FreeRTOS Mutexes (`SemaphoreHandle_t`) or passed by value through FreeRTOS Queues.
*   Never perform blocking operations or memory allocation in callback contexts (e.g. NimBLE GAP/GATT callbacks, WiFi event handlers).

---

## 4. Header Cleanliness
*   Use standard `#ifndef / #define` include guards in all headers.
*   Wrap C headers with C++ guards:
    ```c
    #ifdef __cplusplus
    extern "C" {
    #endif

    /* declarations */

    #ifdef __cplusplus
    }
    #endif
    ```

---

## 5. Web UI Asset Pipeline (MANDATORY FOR UI EDITS)
*   **Never Edit `src/web_page.h` Manually**: `src/web_page.h` is auto-generated with pre-compressed gzipped bytes (`PAGE_INDEX_HTML_GZ`), `PAGE_INDEX_ETAG`, and `PAGE_FAVICON_SVG`.
*   **Edit Sources in `web/`**: Make all HTML/CSS/JS/SVG changes in `web/index.html`, `web/style.css`, `web/app.js`, and `web/favicon.svg`.
*   **Regenerate Before Building or Committing**: After any `web/` edit, run:
    ```bash
    python3 tools/build_web.py
    ```
    and commit both the `web/` changes and the regenerated `src/web_page.h`.
*   **Performance & Offline Constraints**:
    *   Keep the UI 100% offline/SoftAP-safe (`192.168.4.1`) — zero external CDNs, webfonts, or charting libraries.
    *   Preserve the visibility-aware, tab-aware, in-flight-guarded polling scheduler (`pollTick` / `POLL_TASKS` in `web/app.js`) to minimize Core 0 HTTP load and protect Wi-Fi/BLE coexistence.
    *   Register new equipment Overview tiles in `EQUIPMENT_RENDERERS` (`web/app.js`) so future equipment scales cleanly within flash limits.

---

## 6. Post-Edit Compilation & Build Verification (MANDATORY)
*   **Always Run**: After finishing ESP code edits, always run:
    ```bash
    devcontainer exec pio run -e esp32dev
    ```
    *(Do **not** append `-t build`: when a `build/` directory exists in the workspace, SCons treats `build` as an already up-to-date file target and skips compiling changed `.c` files.)*
*   **Fix Build Errors**: Immediately inspect compiler diagnostics and fix any syntax, type, header inclusion, or linker errors until the build succeeds cleanly before proceeding.
