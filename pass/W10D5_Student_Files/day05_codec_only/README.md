## Local Rejection vs. Upstream Authorization:
### Questions

1. Why can a gateway reject a request locally while an upstream authorization remains necessary for allowed requests?

The gateway can reject requests locally for deterministic checks it already has data for—like message format, Luhn validity, amount limits, or registered merchants—saving upstream bandwidth and responding immediately. However, allowed requests still need upstream authorization because only the issuer knows the live account balance, credit limit, card status, and PIN/cryptogram validity.

2. Explain how backpressure differs from a transaction policy check.

Backpressure is transport-level flow control (pausing socket reads when outbound buffers fill up) to protect memory and CPU from fast senders or slow receivers without inspecting message contents. A transaction policy check is a business rule (like validating DE2, DE4, or DE42) that decides whether a specific payment is allowed to proceed.

3. Why should policy evaluation return an explicit result and reason instead of mixing database writes into every rule?

Returning an explicit decision and reason code keeps policy logic pure and easy to unit-test without a live database. It also centralizes persistence into one atomic transaction path instead of duplicating SQL INSERT logic across every rule.

4. What is the risk of treating an SQL lookup failure as “merchant not registered”?

Risk of Treating an SQL Lookup Failure as "Merchant Not Registered":
Treating a database error (like a locked DB or I/O failure) as a merchant decline (DE39=03) falsely rejects valid merchants and hides real infrastructure outages behind normal-looking business declines.

5. Why is a monotonic clock preferable to wall-clock time when measuring gateway latency?

A monotonic clock (steady_clock) strictly increases and ignores NTP syncs or system clock adjustments, whereas wall-clock time (system_clock) can jump backward or forward and produce negative or distorted latency measurements.