# Architecture

## Current status

This is the initial application scaffold. The UI is not connected to a production backend yet; no radio or transfer functionality is claimed.

## Intended boundary

The application will keep Kirigami presentation, application orchestration, backend interfaces, the Owly production adapter, deterministic mock adapter, KDE integration and persistence in separate modules. The production integration choice is pending inspection of Owly and other candidate backends. See the architecture decision records as the audit progresses.
