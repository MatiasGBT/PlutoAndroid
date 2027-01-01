// What other modules do on the console: create and signal system events.
#include "src/os_sync.h"

extern "C" {
void hle_system_event_init(OsEvent *e, bool auto_clear) { os_event_init(e, false, auto_clear); }
void hle_system_event_signal(OsEvent *e) { os_event_signal(e); }
void hle_system_event_clear(OsEvent *e) { os_event_clear(e); }
}
