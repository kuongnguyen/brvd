# Platform abstraction

IClock::now returns monotonic uint64 milliseconds. EspClock converts esp_timer
microseconds; its implementation is excluded from host builds. FakeClock starts
at zero and advances explicitly; overflow is rejected without changing time.
No wall clock or uncontrolled randomness participates in portable logic.

ILogger consumes a borrowed string_view synchronously and must not retain it.
The SDK logger adapter is in firmware composition. Missing logger is permitted.
No exception crosses an API boundary. No host package downloads or alternate
algorithm implementation are used in tests. References supplied to application
and transport must outlive their consumers. APIs are single-threaded.
