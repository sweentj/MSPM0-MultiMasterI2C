# Sensor module firmware state machines

Proposed design for the MSPM0L1117 module family. Communications owns the host session. Application owns module readiness, measurements and flash access. The conductivity driver controls the excitation sequence. [Module architecture](MODULE_ARCHITECTURE.md)

## I²C communications task

```mermaid
stateDiagram-v2
    direction LR
    [*] --> OFFLINE
    OFFLINE --> WAKING: External wake / enable bridge
    WAKING --> ONLINE: Guard elapsed and bus ready
    WAKING --> OFFLINE: Wake timeout / release bridge
    ONLINE --> CLOSING: Session timeout or close request
    CLOSING --> ONLINE: Valid traffic resumes
    CLOSING --> OFFLINE: Bus idle and reply obligations complete
```

While online, communications dispatches complete commands and serves status polls even when application owns the flash slot. Each I²C read uses the same published reply through the end of that transaction.

## Application task

One event loop maintains the following three states independently. Each completion carries the ID of the operation that started it.

### Module readiness

```mermaid
stateDiagram-v2
    direction LR
    [*] --> INITIALIZING
    INITIALIZING --> READY: Startup succeeds
    INITIALIZING --> FAULT: Startup fails
    READY --> FAULT: Module-level fault
    FAULT --> INITIALIZING: Recovery requested
```

### Measurement request

```mermaid
stateDiagram-v2
    direction LR
    [*] --> IDLE
    IDLE --> ACTIVE: Start accepted / capture settings and run ID
    ACTIVE --> IDLE: Matching terminal result
    ACTIVE --> STOPPING: Stop requested or deadline expired
    STOPPING --> IDLE: Matching driver completion with outputs safe
```

A second start while active or stopping returns BUSY. Application retains the last completed result while a new run is active. A late completion with a different run ID leaves the current run untouched.

### Flash operation

```mermaid
stateDiagram-v2
    direction LR
    [*] --> IDLE
    IDLE --> READING: Read accepted
    READING --> IDLE: Read completes / return filled slot
    READING --> IDLE: Read fails and driver releases slot
    IDLE --> WRITING: Write accepted
    WRITING --> IDLE: Programming verified / report success
    WRITING --> IDLE: Write fails and driver releases slot
```

Application serializes bulk operations with settings saves. On timeout, it keeps the slot until the driver finishes using it. After a successful read, the flash operation is idle while communications retains the data for the host.

## Conductivity driver

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> Excitation: Finite or continuous start accepted
    state "Excitation sequence" as Excitation
    state Excitation {
        [*] --> ARMING
        ARMING --> RUNNING: Analog path ready
        ARMING --> FINISHING: Stop before first edge
        RUNNING --> STOP_PENDING: Stop requested
        RUNNING --> FINISHING: Nth full cycle completed
        STOP_PENDING --> FINISHING: Safe cycle boundary reached
        FINISHING --> [*]: Final sample or cancellation cleanup complete
    }
    Excitation --> IDLE: Normal completion / report run ID
    Excitation --> FAULT: Hardware fault or deadline / force safe pins
    FAULT --> IDLE: Recovery succeeds and idle outputs confirmed
```

Timer events advance the drive phase while running and while waiting for a safe stop boundary. Entering FINISHING disarms excitation and restores idle outputs. A continuous run ends on stop or fault. A fault in any excitation state invalidates partial data and reports the run ID.

## Shared 256-byte flash payload slot

```mermaid
stateDiagram-v2
    [*] --> FREE
    FREE --> RX_FILLING: Host begins write
    RX_FILLING --> APP_OWNED: Complete valid write queued
    RX_FILLING --> FREE: Receive aborted or request rejected
    FREE --> APP_OWNED: Valid flash read queued
    APP_OWNED --> FREE: Write finished or terminal error
    APP_OWNED --> TX_RETAINED: Read succeeds / publish payload
    TX_RETAINED --> FREE: Retry window closed and no active I2C read
```

The queue carries a descriptor with a slot ID. A second flash request while the slot is occupied returns BUSY. A host disconnect leaves application ownership intact until the driver releases the buffer. During readout, the transport keeps the published bytes immutable across polls and retries. [Bulk flash transfer contract](MODULE_ARCHITECTURE.md#bulk-flash-transfers)
