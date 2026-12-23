#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace audio {

/// Windowed real FFT producing a magnitude spectrum in dBFS, 0 being a
/// full-scale sine wave. analyze() does not allocate.
class SpectrumAnalyzer {
public:
  /// `fft_size` must be even; it is rounded up to the next power of two.
  explicit SpectrumAnalyzer(std::size_t fft_size = 2048);
  ~SpectrumAnalyzer();

  /// Quietest level reported; bins below this are clamped.
  static constexpr float kFloorDb = -100.0f;

  std::size_t fft_size() const { return fft_size_; }

  float bin_frequency(std::size_t bin, uint32_t sample_rate) const;

  /// Analyzes the last fft_size of `samples`, zero-padded when there are fewer.
  /// `smoothing` in [0, 1) slows how levels fall; they rise at once.
  void analyze(const float *samples, std::size_t count, float smoothing);

  void reset();

  const std::vector<float> &magnitudes_db() const { return magnitudes_db_; }

private:
  struct Plan;

  std::size_t fft_size_;
  float scale_; // converts FFT magnitude to a full-scale-sine ratio
  std::vector<float> window_;
  std::vector<float> magnitudes_db_;
  std::vector<float> input_;
  std::unique_ptr<Plan> plan_;
};

} // namespace audio
