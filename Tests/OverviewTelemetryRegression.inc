// Included after AegisNT.cpp and IntegrationCheck in the production GUI harness.
// Samples use fixed monotonic timestamps; no sleeps, network traffic or windows
// are needed to exercise the same sampler and gauge methods as Overview.
void IntegrationCheckOverviewTelemetry() {
    struct Adapter {
        quint64 Id, Receive, Send;
    };
    const auto Snapshot = [](std::initializer_list<Adapter> Adapters, bool PhysicalOnly = true) {
        NetworkTrafficSnapshot Value;
        Value.Available = true;
        Value.PhysicalOnly = PhysicalOnly;
        for (const auto &Entry : Adapters) {
            Value.Interfaces.insert(Entry.Id, {Entry.Receive, Entry.Send});
            Value.InBytes += Entry.Receive;
            Value.OutBytes += Entry.Send;
        }
        return Value;
    };
    const auto Unknown = [](const NetworkTrafficRateSample &Value, const char *Description) {
        IntegrationCheck(!Value.Available && Value.ReceiveRate == 0 && Value.SendRate == 0 &&
                         Value.IntervalMs == 0, Description);
    };
    const auto Rate = [](const NetworkTrafficRateSample &Value, quint64 Receive, quint64 Send,
                         qint64 Interval, const char *Description) {
        IntegrationCheck(Value.Available && Value.ReceiveRate == Receive && Value.SendRate == Send &&
                         Value.IntervalMs == Interval, Description);
    };

    {
        NetworkTrafficRateSampler Sampler;
        Unknown(Sampler.Sample(Snapshot({{11, 10000, 20000}, {22, 5000, 9000}}), 1000),
                "network cumulative counters first establish a baseline, not a rate");
        Rate(Sampler.Sample(Snapshot({{22, 6500, 10200}, {11, 13000, 20300}}), 2500),
             3000, 1000, 1500, "network rate aggregates adapter deltas over the actual 1500 ms interval");
        const auto Current = Snapshot({{11, 19000, 22100}, {22, 9500, 11700}});
        Rate(Sampler.Sample(Current, 5500), 3000, 1100, 3000,
             "a delayed network sample divides by elapsed time rather than the refresh timer period");
        Rate(Sampler.Sample(Current, 7500), 0, 0, 2000,
             "unchanged valid counters report genuine zero traffic, distinct from unknown");
        Sampler.Reset();
        Unknown(Sampler.Sample(Current, 8500), "explicit network reset discards the previous baseline");
    }
    {
        NetworkTrafficRateSampler Sampler;
        Sampler.Sample(Snapshot({{11, 100, 200}, {22, 300, 400}}), 1000);
        Unknown(Sampler.Sample(Snapshot({{11, 1100, 1200}, {33, 9000, 10000}}), 2000),
                "same-size adapter replacement cannot turn cumulative counters into a rate");
        Rate(Sampler.Sample(Snapshot({{33, 9500, 10100}, {11, 2100, 1700}}), 3000),
             1500, 600, 1000, "adapter replacement establishes a usable new per-interface baseline");
        Unknown(Sampler.Sample(Snapshot({{11, 2200, 1800}}), 4000),
                "adapter removal invalidates the old aggregate baseline");
        Rate(Sampler.Sample(Snapshot({{11, 2700, 2400}}), 5000), 500, 600, 1000,
             "network sampling recovers after adapter removal");
        Unknown(Sampler.Sample(Snapshot({{11, 2800, 2500}}, false), 6000),
                "physical-to-virtual adapter scope changes require a fresh baseline");
        Rate(Sampler.Sample(Snapshot({{11, 3000, 2800}}, false), 7000), 200, 300, 1000,
             "the new adapter scope resumes normal rates after its baseline");
        Unknown(Sampler.Sample(Snapshot({{11, 3100, 2900}, {44, 50000, 60000}}, false), 8000),
                "a newly connected adapter cannot contribute its lifetime bytes as throughput");
        Rate(Sampler.Sample(Snapshot({{11, 3200, 3100}, {44, 50300, 60400}}, false), 9000),
             400, 600, 1000, "sampling resumes from the new adapter set after connection");
    }
    {
        NetworkTrafficRateSampler Sampler;
        Sampler.Sample(Snapshot({{11, 10000, 20000}}), 1000);
        Unknown(Sampler.Sample(Snapshot({{11, 20, 21000}}), 2000),
                "receive counter wrap or reset is unavailable instead of an unsigned spike");
        Rate(Sampler.Sample(Snapshot({{11, 120, 21200}}), 3000), 100, 200, 1000,
             "receive counter reset recovers from the reset value");
        Unknown(Sampler.Sample(Snapshot({{11, 220, 5}}), 4000),
                "send counter wrap invalidates both directions of the sample");
        Rate(Sampler.Sample(Snapshot({{11, 270, 80}}), 4500), 100, 150, 500,
             "send counter reset uses the new baseline and measured interval");
        Unknown(Sampler.Sample({}, 5000), "a failed network query clears the rate baseline");
        Unknown(Sampler.Sample(Snapshot({{11, 50000, 70000}}), 6000),
                "first successful query after failure is still a baseline sample");
        Rate(Sampler.Sample(Snapshot({{11, 52000, 71000}}), 8000), 1000, 500, 2000,
             "network rates resume without spanning the failed-query gap");
    }
    {
        NetworkTrafficRateSampler Sampler;
        Sampler.Sample(Snapshot({{11, 900, 900}, {22, 100, 100}}), 1000);
        Unknown(Sampler.Sample(Snapshot({{11, 10, 1000}, {22, 100000, 100000}}), 2000),
                "a reset on one adapter cannot be hidden by another adapter's increasing totals");
        Sampler.Reset();
        Unknown(Sampler.Sample(Snapshot({}), 3000), "no connected adapters still requires a first baseline");
        Rate(Sampler.Sample(Snapshot({}), 4000), 0, 0, 1000,
             "a successful empty adapter query reports zero traffic after its baseline");
    }
    {
        NetworkTrafficRateSampler Sampler;
        Sampler.Sample(Snapshot({{11, 100, 100}}), 1000);
        Unknown(Sampler.Sample(Snapshot({{11, 500, 900}}), 1000),
                "zero elapsed time is rejected without dividing by zero");
        Rate(Sampler.Sample(Snapshot({{11, 600, 1100}}), 2000), 100, 200, 1000,
             "a same-time sample replaces the baseline instead of accumulating its discarded bytes");
        Unknown(Sampler.Sample(Snapshot({{11, 900, 1600}}), 1500),
                "a backwards timestamp is unavailable");
        Rate(Sampler.Sample(Snapshot({{11, 1100, 1900}}), 2500), 200, 300, 1000,
             "a backwards timestamp rebuilds the baseline for the next sample");
        Unknown(Sampler.Sample(Snapshot({{11, 1200, 2000}}), 0),
                "invalid monotonic timestamps reset network sampling");
        Unknown(Sampler.Sample(Snapshot({{11, 1300, 2100}}), 3000),
                "network sampling needs a new baseline after an invalid timestamp");
        Rate(Sampler.Sample(Snapshot({{11, 1400, 2200}}), 4000), 100, 100, 1000,
             "network sampling recovers after an invalid timestamp");
    }
    {
        NetworkTrafficRateSampler Sampler;
        Sampler.Sample(Snapshot({{11, 0, 0}}), 1000);
        const auto Maximum = std::numeric_limits<quint64>::max();
        Rate(Sampler.Sample(Snapshot({{11, Maximum, Maximum}}), 1001), Maximum, Maximum, 1,
             "network byte-rate conversion saturates instead of overflowing on extreme counters");
    }

    AegisNT::CpuUsageSampler CpuSampler;
    const int FirstCpuSample = CpuSampler.Sample();
    IntegrationCheck(FirstCpuSample == -1,
                     "a new CPU sampler reports unknown regardless of native query success or failure");
    PerformanceDashboardCard CpuCard(Fluent::IconType::DEVELOPER_TOOLS, "CPU",
                                     "Processor utilization and topology.");
    CpuCard.UpdateDashboard(FirstCpuSample, "Unknown", "", "", "", "CPU utilization", 1000);
    auto *CpuGauge = CpuCard.findChild<QWidget *>("NlCircularGauge");
    auto *CpuSummary = CpuCard.findChild<QLabel *>("NlDashboardSummary");
    IntegrationCheck(CpuGauge && CpuSummary, "CPU dashboard publishes a gauge and summary");
    const auto Missing = QString::fromUtf8("—");
    IntegrationCheck(!CpuGauge->property("NlGaugeAvailable").toBool() &&
                     CpuGauge->property("NlGaugePercent").toInt() == -1 &&
                     CpuGauge->property("NlGaugeValue").toString() == Missing &&
                     CpuSummary->text() == AegisNT::TranslateText("Unknown"),
                     "CPU warmup remains visibly unknown instead of a fabricated zero percent");
    CpuCard.UpdateDashboard(0, "0%", "", "", "", "CPU utilization", 2000);
    IntegrationCheck(CpuGauge->property("NlGaugeAvailable").toBool() &&
                     CpuGauge->property("NlGaugePercent").toInt() == 0 &&
                     CpuGauge->property("NlGaugeValue").toString() == "0%",
                     "a genuine zero CPU sample remains distinct from warmup");
    CpuCard.UpdateDashboard(-1, "Unknown", "", "", "", "CPU utilization", 3000);
    CpuCard.UpdateDashboard(42, "42%", "", "", "", "CPU utilization", 4000);
    const auto CpuHistory = CpuGauge->property("NlGaugeHistory").toList();
    IntegrationCheck(CpuHistory.size() == 4 && CpuHistory[0].toDouble() < 0 &&
                     CpuHistory[1].toDouble() == 0 && CpuHistory[2].toDouble() < 0 &&
                     CpuHistory[3].toDouble() == 42,
                     "CPU history retains explicit gaps around unavailable samples");

    CircularGaugeWidget TrafficGauge;
    TrafficGauge.SetValue(65, "Previous percentage metric", 1000);
    TrafficGauge.SetRate(true, 2048, 1024, "Receive / transmit", 2500, 1500);
    IntegrationCheck(TrafficGauge.property("NlGaugeMode").toString() == "rate" &&
                     TrafficGauge.property("NlGaugeHistoryUnit").toString() == "B/s" &&
                     TrafficGauge.property("NlGaugePercent").toInt() == -1 &&
                     TrafficGauge.property("NlGaugeAvailable").toBool(),
                     "throughput publishes byte-rate semantics with no percentage denominator");
    IntegrationCheck(TrafficGauge.property("NlGaugeReceiveRate").toULongLong() == 2048 &&
                     TrafficGauge.property("NlGaugeSendRate").toULongLong() == 1024 &&
                     TrafficGauge.property("NlGaugeValue").toString() == "2.0 KiB/s" &&
                     TrafficGauge.property("NlGaugeSecondaryValue").toString() == "1.0 KiB/s" &&
                     TrafficGauge.property("NlGaugeSampleIntervalMs").toLongLong() == 1500,
                     "throughput exposes both measured rates, correct units and elapsed interval");
    IntegrationCheck(TrafficGauge.property("NlGaugeHistory").toList().size() == 1,
                     "changing gauge units discards percentage history before recording byte rates");
    TrafficGauge.SetRate(false, 9999, 8888, "Receive / transmit", 3500, 0);
    IntegrationCheck(!TrafficGauge.property("NlGaugeAvailable").toBool() &&
                     !TrafficGauge.property("NlGaugeReceiveRate").isValid() &&
                     !TrafficGauge.property("NlGaugeSendRate").isValid() &&
                     TrafficGauge.property("NlGaugeValue").toString() == Missing &&
                     TrafficGauge.property("NlGaugeSecondaryValue").toString() == Missing,
                     "unavailable throughput removes stale measurements and displays unknown in both directions");
    TrafficGauge.SetRate(true, 0, 0, "Receive / transmit", 5000, 1500);
    const auto ReceiveHistory = TrafficGauge.property("NlGaugeHistory").toList();
    const auto SendHistory = TrafficGauge.property("NlGaugeSecondaryHistory").toList();
    const auto RateTimes = TrafficGauge.property("NlGaugeHistoryTimes").toList();
    IntegrationCheck(ReceiveHistory.size() == 3 && SendHistory.size() == 3 && RateTimes.size() == 3 &&
                     ReceiveHistory[0].toDouble() == 2048 && SendHistory[0].toDouble() == 1024 &&
                     ReceiveHistory[1].toDouble() < 0 && SendHistory[1].toDouble() < 0 &&
                     ReceiveHistory[2].toDouble() == 0 && SendHistory[2].toDouble() == 0 &&
                     RateTimes[0].toLongLong() == 2500 && RateTimes[1].toLongLong() == 3500 &&
                     RateTimes[2].toLongLong() == 5000,
                     "both throughput histories retain the same unknown gap and actual sample times");
    IntegrationCheck(TrafficGauge.property("NlGaugeAvailable").toBool() &&
                     TrafficGauge.property("NlGaugeValue").toString() == "0 B/s" &&
                     TrafficGauge.property("NlGaugeSecondaryValue").toString() == "0 B/s",
                     "valid idle throughput displays zero byte rates, never zero percent");
    TrafficGauge.SetValue(23, "CPU utilization", 6000);
    IntegrationCheck(TrafficGauge.property("NlGaugeMode").toString() == "percent" &&
                     TrafficGauge.property("NlGaugeHistoryUnit").toString() == "%" &&
                     TrafficGauge.property("NlGaugeHistory").toList().size() == 1 &&
                     !TrafficGauge.property("NlGaugeReceiveRate").isValid() &&
                     !TrafficGauge.property("NlGaugeSendRate").isValid() &&
                     TrafficGauge.property("NlGaugeSecondaryValue").toString().isEmpty(),
                     "returning to percentage mode removes byte-rate history and stale secondary values");

    CircularGaugeWidget BoundedHistory;
    for (int Index = 0; Index < 65; ++Index)
        BoundedHistory.SetRate(Index != 61, 100 + Index, 200 + Index, "Receive / transmit",
                               10000 + Index * 1000, 1000);
    const auto RecentReceive = BoundedHistory.property("NlGaugeHistory").toList();
    const auto RecentSend = BoundedHistory.property("NlGaugeSecondaryHistory").toList();
    const auto RecentTimes = BoundedHistory.property("NlGaugeHistoryTimes").toList();
    IntegrationCheck(RecentReceive.size() == 60 && RecentSend.size() == 60 && RecentTimes.size() == 60 &&
                     RecentReceive.first().toDouble() == 105 && RecentSend.first().toDouble() == 205 &&
                     RecentTimes.first().toLongLong() == 15000 && RecentTimes.last().toLongLong() == 74000 &&
                     RecentReceive[56].toDouble() < 0 && RecentSend[56].toDouble() < 0 &&
                     RecentTimes[56].toLongLong() == 71000,
                     "bounded history evicts matching samples in both series without losing gap alignment");
    std::cout << "PASS: Overview telemetry regression checks\n";
}
