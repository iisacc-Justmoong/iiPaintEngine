#include <iiPaintEngine>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

std::uint8_t sample(const RasterSelectionData& mask, int x, int y)
{
    if (x < 0 || y < 0 || x >= mask.bounds.width || y >= mask.bounds.height) return 0;
    return mask.alpha[std::size_t(y) * mask.bounds.width + x];
}

// Direct, deliberately small reference kernels keep expected behavior separate
// from the optimized implementation and exercise partial-coverage masks.
std::vector<std::uint8_t> referenceBorder(const RasterSelectionData& mask, unsigned width)
{
    auto result = mask.alpha;
    const int outer = int((width + 1) / 2), inner = int(width / 2);
    for (int y = 0; y < mask.bounds.height; ++y) for (int x = 0; x < mask.bounds.width; ++x) {
        int maximum = 0, minimum = 255;
        for (int dy = -outer; dy <= outer; ++dy) for (int dx = -outer; dx <= outer; ++dx)
            maximum = std::max(maximum, int(sample(mask, x + dx, y + dy)));
        for (int dy = -inner; dy <= inner; ++dy) for (int dx = -inner; dx <= inner; ++dx)
            minimum = std::min(minimum, int(sample(mask, x + dx, y + dy)));
        result[std::size_t(y) * mask.bounds.width + x] = std::uint8_t(maximum - minimum);
    }
    return result;
}

std::vector<std::uint8_t> referenceSmooth(const RasterSelectionData& mask, unsigned radius)
{
    auto result = mask.alpha;
    const int r = int(radius);
    for (int y = 0; y < mask.bounds.height; ++y) for (int x = 0; x < mask.bounds.width; ++x) {
        std::vector<std::uint8_t> samples;
        for (int dy = -r; dy <= r; ++dy) for (int dx = -r; dx <= r; ++dx)
            samples.push_back(sample(mask, x + dx, y + dy));
        const auto middle = samples.begin() + samples.size() / 2;
        std::nth_element(samples.begin(), middle, samples.end());
        result[std::size_t(y) * mask.bounds.width + x] = *middle;
    }
    return result;
}
}

int main() try {
    const SelectionNeighborhoodBudget budget{100000, 100000000, 16 * 1024 * 1024};
    RasterSelectionData mask{{{-3, 5}, 7, 7}, std::vector<std::uint8_t>(49)};
    for (int y = 2; y <= 4; ++y) for (int x = 2; x <= 4; ++x) mask.alpha[std::size_t(y) * 7 + x] = 255;
    const auto original = mask.alpha;
    auto border = SelectionCenteredBorder{}.execute(mask, 2, budget);
    require(border && border->alpha == referenceBorder(mask, 2), "centered two-pixel border is incorrect");
    require(border->alpha[3 * 7 + 3] == 0 && border->alpha[1 * 7 + 3] == 255 &&
            border->alpha[2 * 7 + 3] == 255, "border did not include both sides of the edge");
    require(mask.alpha == original, "border modified borrowed input");

    std::mt19937 random(187); // Deterministic small-mask coverage of odd widths and soft alpha.
    for (int trial = 0; trial < 30; ++trial) {
        RasterSelectionData input{{{7, -9}, 1 + int(random() % 8), 1 + int(random() % 8)}, {}};
        input.alpha.resize(std::size_t(input.bounds.width) * input.bounds.height);
        for (auto& value : input.alpha) value = std::uint8_t(random() % 256);
        const auto before = input.alpha;
        for (unsigned width = 1; width <= 6; ++width) {
            auto actual = SelectionCenteredBorder{}.execute(input, width, budget);
            require(actual && actual->alpha == referenceBorder(input, width), "border differs from reference");
        }
        for (unsigned radius = 1; radius <= 3; ++radius) {
            auto actual = SelectionMedianSmoother{}.execute(input, radius, budget);
            require(actual && actual->alpha == referenceSmooth(input, radius), "smooth differs from reference");
        }
        require(input.alpha == before, "selection refinement modified borrowed input");
    }
    RasterSelectionData binary{{{0, 0}, 3, 3}, {255,255,255,255,255,0,0,0,0}};
    auto majority = SelectionMedianSmoother{}.execute(binary, 1, budget);
    require(majority && majority->alpha[4] == 255, "smooth lost a selected majority");
    binary.alpha[4] = 0;
    auto minority = SelectionMedianSmoother{}.execute(binary, 1, budget);
    require(minority && minority->alpha[4] == 0, "smooth retained a selected minority");
    auto widest = SelectionCenteredBorder{}.execute(mask, 200, budget);
    require(widest && std::ranges::all_of(widest->alpha, [](auto value) { return value == 255; }),
            "maximum border width or zero-padded boundary is incorrect");
    auto widestSmooth = SelectionMedianSmoother{}.execute(mask, 100, budget);
    require(widestSmooth && std::ranges::all_of(widestSmooth->alpha, [](auto value) { return value == 0; }),
            "maximum smooth radius or zero-padded boundary is incorrect");
    require(!SelectionCenteredBorder{}.execute(mask, 0, budget) &&
            !SelectionCenteredBorder{}.execute(mask, 201, budget) &&
            !SelectionMedianSmoother{}.execute(mask, 0, budget) &&
            !SelectionMedianSmoother{}.execute(mask, 101, budget), "out-of-range input was accepted");
    const SelectionNeighborhoodBudget tiny{1, 1, 1};
    require(!SelectionCenteredBorder{}.execute(mask, 2, tiny) &&
            !SelectionMedianSmoother{}.execute(mask, 1, tiny) && mask.alpha == original,
            "budget failure changed the input");
    for (const auto limited : {SelectionNeighborhoodBudget{48,100000000,16*1024*1024},
                               SelectionNeighborhoodBudget{100000,1,16*1024*1024},
                               SelectionNeighborhoodBudget{100000,100000000,1}}) {
        const auto a = SelectionCenteredBorder{}.execute(mask, 2, limited);
        const auto b = SelectionMedianSmoother{}.execute(mask, 1, limited);
        require(!a && a.error() == RasterOperationError::BudgetExceeded &&
                !b && b.error() == RasterOperationError::BudgetExceeded && mask.alpha == original,
                "a specific selection neighborhood budget was not enforced");
    }
    const auto expectedConcurrent = referenceBorder(mask, 2);
    std::atomic<bool> concurrentOk{true};
    std::vector<std::jthread> workers;
    for (int i = 0; i < 4; ++i) workers.emplace_back([&] {
        for (int n = 0; n < 20; ++n) {
            const auto result = SelectionCenteredBorder{}.execute(mask, 2, budget);
            if (!result || result->alpha != expectedConcurrent) concurrentOk = false;
        }
    });
    for (auto& worker : workers) worker.join();
    require(concurrentOk && mask.alpha == original, "independent concurrent calls changed shared input");
    std::cout << "SELECTION_REFINEMENT_CONTRACT_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
