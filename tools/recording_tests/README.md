# Test recording regression suite

From PowerShell, run `./tools/recording_tests/run.ps1 -JavaHome <JDK21 path>`.
Uses the Kotlin 2.0.21 compiler and jars already downloaded into the Gradle cache; no new app dependencies.
Compiles the production AudioMetrics, MetricCsv and TestRecording sources directly, then tests interval timing,
full schema coverage, CSV round trips, file ordering, retained sessions, export retry and I/O failure reporting.
Android system file-picker integration still requires a device test.
