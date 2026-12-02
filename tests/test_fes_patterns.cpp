// Offline tests: no P24, Exo or serial port is needed.
#include "fes_patterns.hpp"
#include "workshop_settings.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <sstream>
#include <vector>

// Stand-ins for the workshop runtime. This test never opens a serial port.
std::atomic<bool> fes_pattern_running{false};
WorkshopSettings workshop_settings;

static void near(double got, double expected)
{
    if (std::abs(got - expected) > 1e-8) {
        std::cerr << "Expected " << expected << ", got " << got << '\n';
        std::abort();
    }
}

int main()
{
    FesPatternConfig cfg;
    cfg.current_mA = 10;
    cfg.on_ms = 3000;
    cfg.ramp_up_ms = 500;
    cfg.ramp_down_ms = 700;
    const std::vector<BiomimeticPoint> empty;

    // RECTANGULAR: exactly constant current throughout ON.
    near(current_during_fes_on(cfg, FesPatternType::RECTANGULAR, 0, empty), 10);
    near(current_during_fes_on(cfg, FesPatternType::RECTANGULAR, 2999, empty), 10);

    // TRAPEZOIDAL: UP 0.5 s, plateau 1.8 s, DOWN 0.7 s.
    near(current_during_fes_on(cfg, FesPatternType::TRAPEZOIDAL, 0, empty), 0);
    near(current_during_fes_on(cfg, FesPatternType::TRAPEZOIDAL, 250, empty), 5);
    near(current_during_fes_on(cfg, FesPatternType::TRAPEZOIDAL, 500, empty), 10);
    near(current_during_fes_on(cfg, FesPatternType::TRAPEZOIDAL, 2300, empty), 10);
    near(current_during_fes_on(cfg, FesPatternType::TRAPEZOIDAL, 2650, empty), 5);
    near(current_during_fes_on(cfg, FesPatternType::TRAPEZOIDAL, 3000, empty), 0);

    // BIOMIMETIC: use the same CSV that students edit in patterns/.
    std::vector<BiomimeticPoint> profile;
    assert(load_biomimetic_csv("./patterns/biomimetic.csv", profile));
    assert(profile.size() == 501);
    cfg.on_ms = 2000;
    near(current_during_fes_on(cfg, FesPatternType::BIOMIMETIC, 0, profile), 0);
    near(current_during_fes_on(cfg, FesPatternType::BIOMIMETIC, 800, profile), 10);
    near(current_during_fes_on(cfg, FesPatternType::BIOMIMETIC, 2000, profile), 0);
    near(biomimetic_amplitude(profile, 1.0), 0);

    // Interpolator: a triangular three-point profile.
    const std::vector<BiomimeticPoint> triangle{{0,0},{0.5,1},{1,0}};
    near(biomimetic_amplitude(triangle, 0.25), 0.5);
    near(biomimetic_amplitude(triangle, 0.75), 0.5);

    // Alternate independently configured movements, with a pause after each.
    using Phase = FesPatternPhase;
    FesSequenceConfig sequence;
    sequence.movement_count = 2;
    sequence.repetitions = 2;
    sequence.movements[0].config.on_ms = 1500;
    sequence.movements[0].config.off_ms = 400;
    sequence.movements[1].config.on_ms = 1200;
    sequence.movements[1].config.off_ms = 600;
    FesSequenceState state{Phase::ON, 0, 1};

    for (int cycle = 1; cycle <= 2; ++cycle)
    {
        assert(!advance_fes_phase(sequence, state, 1499));
        assert(state.phase == Phase::ON && state.movement == 0 && state.repetition == cycle);
        // Even a late tick enters OFF first and cannot skip the pause.
        assert(advance_fes_phase(sequence, state, 2100));
        assert(state.phase == Phase::OFF && state.movement == 0);
        assert(!advance_fes_phase(sequence, state, 399));
        assert(advance_fes_phase(sequence, state, 400));
        assert(state.phase == Phase::ON && state.movement == 1 && state.repetition == cycle);
        assert(!advance_fes_phase(sequence, state, 1199));
        assert(advance_fes_phase(sequence, state, 1200));
        assert(state.phase == Phase::OFF && state.movement == 1);
        assert(!advance_fes_phase(sequence, state, 599));
        assert(advance_fes_phase(sequence, state, 600));
    }
    assert(state.phase == Phase::COMPLETE && state.repetition == 2);
    assert(!advance_fes_phase(sequence, state, 1000));

    // Check terminal input publishes both movements and rejects duplicate channels.
    for (const int triceps_channel : {4, 2})
    {
        std::istringstream input("4\n2\n10\n30\n400\n1.5\n0.4\n4\n" +
            std::to_string(triceps_channel) + "\n11\n25\n350\n1.2\n0.6\n2\n");
        auto *previous_input = std::cin.rdbuf(input.rdbuf());
        configure_fes_pattern(FesPatternType::FLEXION_EXTENSION);
        std::cin.rdbuf(previous_input);
        if (triceps_channel == 4)
        {
            assert(selected_fes_pattern.load() == FesPatternType::FLEXION_EXTENSION);
            const auto &flex = flexion_extension_config.movements[0].config;
            const auto &ext = flexion_extension_config.movements[1].config;
            assert(flex.channel == 2 && flex.on_ms == 1500 && flex.off_ms == 400);
            assert(ext.channel == 4 && ext.on_ms == 1200 && ext.off_ms == 600);
            assert(ext.frequency_Hz == 25 && ext.pulse_width_us == 350);
            assert(flexion_extension_config.repetitions == 2);
        }
        else
            assert(selected_fes_pattern.load() == FesPatternType::NONE);
    }

    std::cout << "All waveform and CSV tests passed.\n";
    return 0;
}
