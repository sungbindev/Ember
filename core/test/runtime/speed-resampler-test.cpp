/*
 * ------------------------------------------------------------------------
 * 名称：speed-resampler-test.cpp
 * 说明：调速声音重采样的测试：原速原样输出，加速时采样数按速度减少并取平均，
 *       余量跨调用保留，慢放时采样数增多。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-14
 * 备注：无
 * ------------------------------------------------------------------------
 */

#include <gtest/gtest.h>

#include <vector>

#include "logic/runtime/speed-resampler.hpp"

namespace ember::logic::runtime {
namespace {

TEST(SpeedResampler, TheSamplesAreUnchangedAtNormalSpeed) {
  SpeedResampler resampler;
  std::vector<float> output;
  resampler.process(std::vector<float>{0.1F, -0.2F, 0.3F}, 100, output);
  EXPECT_EQ(output, (std::vector<float>{0.1F, -0.2F, 0.3F}));
}

TEST(SpeedResampler, TwiceTheSpeedAveragesEachPairOfSamples) {
  SpeedResampler resampler;
  std::vector<float> output;
  resampler.process(std::vector<float>{1.0F, 3.0F, -1.0F, 1.0F}, 200, output);
  EXPECT_EQ(output, (std::vector<float>{2.0F, 0.0F}));
}

TEST(SpeedResampler, TheRemainderCarriesOverToTheNextCall) {
  SpeedResampler resampler;
  std::vector<float> output;
  /* 150%：每 3 个输入采样得出 2 个输出采样；分两次给，总数与一次给相同。 */
  resampler.process(std::vector<float>{1.0F, 1.0F}, 150, output);
  const auto first = output;
  resampler.process(std::vector<float>{1.0F, 1.0F}, 150, output);
  EXPECT_EQ(first.size() + output.size(), 2U);
  resampler.process(std::vector<float>(2996, 0.5F), 150, output);
  EXPECT_EQ(output.size(), 1998U);
  for (const float sample : output) EXPECT_NEAR(sample, 0.5F, 1e-6F);
}

TEST(SpeedResampler, SlowSpeedProducesMoreSamples) {
  SpeedResampler resampler;
  std::vector<float> output;
  resampler.process(std::vector<float>(100, 0.25F), 50, output);
  EXPECT_EQ(output.size(), 200U);
}

TEST(SpeedResampler, ResetDropsTheRemainder) {
  SpeedResampler resampler;
  std::vector<float> output;
  resampler.process(std::vector<float>{1.0F}, 200, output);
  EXPECT_TRUE(output.empty());
  resampler.reset();
  resampler.process(std::vector<float>{3.0F, 5.0F}, 200, output);
  EXPECT_EQ(output, (std::vector<float>{4.0F}));
}

}  // namespace
}  // namespace ember::logic::runtime
