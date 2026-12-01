# Reported verification results

Source: final 133-page Vietnamese project report in `Final_Project.zip`, printed pp. 114–119 (PDF pp. 123–128), sections 4.4.1 and 4.4.2. See [selected pages](../report/selected-report-pages.pdf). The original report documents the results; this repository does not claim a new hardware test.

| Metric | Value |
|---|---:|
| Trials | 10 |
| Mean RTT/2 (reported rounded values) | 465.687 ms |
| Minimum | 347.499 ms |
| Maximum | 713.028 ms |
| ≤500 ms | 7/10 |
| <1 s | 10/10 |
| Packet loss | 0% reported across 3 test runs; total sample count not specified |

![Latency plot](latency_rtt.png)

[Transcribed CSV](latency_rtt.csv) • [Vector plot](latency_rtt.svg)

The ESP32 records t1 immediately before publication and t2 when the matching `packet_id` ACK is received. RTT/2 estimates one-way delay under a symmetry assumption; it includes processing and is not a direct synchronized measurement. The final source prints the estimated delay; the original report's full timing log format differs. The report describes prototype testing, not clinical validation, network reliability guarantees, or validated AI accuracy.
