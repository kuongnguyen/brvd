# Application lifecycle

Uninitialized -> Initializing -> Ready -> Running. Initialization connects only
the injected offline transport. Failure enters Failed; invalid operations return
WrongState. Running transport loss enters Degraded and invalidates current
presentation; recover must connect successfully, then enters Ready. Explicit
start resumes Running. Recovery does not turn historical values into valid data.
Active states and Failed can shut down into Stopped; Stopped is terminal.
Shutdown is safe to call repeatedly. A new run requires a new Application.

The single existing app_main task calls tick and yields for 100 ms with
vTaskDelay. Work is bounded; no busy wait, task pinning, additional task or real
transport exists. It exits and shuts down on errors. Host tests inject FakeClock
and never sleep. Firmware compilation is not evidence of P4 runtime operation.
