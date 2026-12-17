#include "board_detect/ops.inl"
#include "board_detect/probe_types.hpp"
#include "board_detect/m5/pmic_ops.hpp"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

namespace bdops = m5gfx::board_detect::ops;
namespace pmicops = m5gfx::board_detect::m5::pmic_ops;
namespace bdetect = m5gfx::board_detect;

struct fake_write_t
{
  std::uint16_t addr;
  std::uint16_t reg;
  std::uint8_t old_value;
  std::uint8_t new_value;
};

struct fake_gpio_t
{
  std::uint16_t pin;
  int value;
};

struct fake_write16_t
{
  std::uint16_t addr;
  std::uint16_t reg;
  std::uint16_t value;
};

struct fake_t
{
  std::map<std::pair<std::uint16_t, std::uint16_t>, std::uint8_t> registers;
  std::vector<fake_write_t> writes;
  std::vector<fake_write16_t> writes16;
  int reads = 0;
  int writes_attempted = 0;
  int read_failures = 0;
  std::vector<int> read_nacks;
  int write_failures = 0;
  int ready_failures = 0;
  int ready_attempts = 0;
  std::uint32_t ready_attempt_ms = 0;
  bool check_ioe_wait = false;
  std::uint32_t ioe_ready_at = 0;
  int wait_notifications = 0;
  std::uint32_t wait_elapsed = 0;
  bool wait_succeeded = false;
  fake_t() {
    host_hardware::reset();
    active = this;
    host_hardware::wire = [this](int addr, int reg, std::uint8_t* data,
                                 std::size_t len, bool write) {
      if (reg < 0) {
        ++ready_attempts;
        host_hardware::now_us += ready_attempt_ms * 1000;
        if (check_ioe_wait) {
          assert(addr == 0x4F);
          return now() >= ioe_ready_at;
        }
        return ready_failures-- <= 0;
      }
      if (check_ioe_wait && addr == 0x4F) { assert(now() >= ioe_ready_at); }
      if (!write) {
        ++reads;
        if (read_failures-- > 0) { return false; }
        for (auto attempt : read_nacks) { if (attempt == reads) { return false; } }
        assert(len == 1);
        *data = registers[std::make_pair(addr, reg)];
        return true;
      }
      ++writes_attempted;
      if (write_failures-- > 0) { return false; }
      if (len == 2) {
        writes16.push_back({std::uint16_t(addr), std::uint16_t(reg),
                            std::uint16_t(data[0] | (std::uint16_t(data[1]) << 8))});
      } else {
        assert(len == 1);
        const auto key = std::make_pair(addr, reg);
        const auto old_value = registers[key];
        registers[key] = *data;
        writes.push_back({std::uint16_t(addr), std::uint16_t(reg), old_value, *data});
      }
      return true;
    };
  }
  std::uint32_t now() const { return bdetect::io::millis(); }
  std::vector<fake_gpio_t> gpios() const {
    std::vector<fake_gpio_t> result;
    for (const auto& event : host_hardware::events) {
      if (event.kind == 4) { result.push_back({std::uint16_t(event.pin), int(event.value)}); }
      if (event.kind == 0) {
        // The shared fake encodes output/input/up/down as 3/0/1/2.
        result.push_back({std::uint16_t(event.pin), 100 + int((event.value + 1) % 4)});
      }
    }
    return result;
  }
  static fake_t* active;
};
fake_t* fake_t::active = nullptr;
static const int ports[] = {0};

static const bdops::i2c_device_t devices[] = {
  { 400000, 0, 0x34, 0, 1, 0 },
};
static const std::int8_t allowed_pins[] = { 4, 5 };
static const bdops::gpio_scope_t gpio_scope = { 40, allowed_pins, 2 };

struct legacy_write_t
{
  std::uint8_t addr;
  std::uint8_t reg;
  std::uint8_t value;
  std::uint8_t keep;
};

static const legacy_write_t legacy_power192[] = {
  { 0x34, 0x95, 0x84, 0x72 }, { 0x34, 0x28, 0xF0, 0x0F },
  { 0x34, 0x12, 0x04, 0xFF }, { 0x34, 0x92, 0x00, 0xF8 },
  { 0x34, 0x96, 0x02, 0xFF }, { 0x34, 0x94, 0x02, 0xFF },
};
static const legacy_write_t legacy_power2101[] = {
  { 0x34, 0x23, 0x00, 0xE0 },
  { 0x34, 0x90, 0x08, 0xF7 }, { 0x34, 0x80, 0x05, 0xFF },
  { 0x34, 0x82, 0x12, 0x00 }, { 0x34, 0x84, 0x6A, 0x00 },
  { 0x34, 0x90, 0x02, 0xFD },
};
static const legacy_write_t legacy_reset192[] = {
  { 0x34, 0x96, 0x00, 0xFD }, { 0x34, 0x94, 0x00, 0xFD },
};
static const legacy_write_t legacy_release192[] = {
  { 0x34, 0x96, 0x02, 0xFF }, { 0x34, 0x94, 0x02, 0xFF },
};
static const legacy_write_t legacy_reset2101[] = { { 0x34, 0x90, 0x00, 0xFD } };
static const legacy_write_t legacy_release2101[] = { { 0x34, 0x90, 0x02, 0xFF } };
// 0x16 differs from the legacy sequence on purpose: the M5PM1 function
// registers use 2 bits per pin, so gpio2 is cleared with bits 5:4 (keep 0xCF),
// not bit 2 (keep 0xFB, which changed the function of gpio1).
static const legacy_write_t legacy_sticks3[] = {
  { 0x6E, 0x09, 0x00, 0x00 }, { 0x6E, 0x16, 0x00, 0xCF },
  { 0x6E, 0x10, 0x04, 0xFF }, { 0x6E, 0x13, 0x00, 0xFB },
  { 0x6E, 0x11, 0x04, 0xFF },
};

static void test_validation()
{
  {
    fake_t fake;
    const bdops::op_t operations[] = {bdops::delay_ms(7), bdops::i2c_write8(1, 0, 0)};
    assert(bdops::run_ops(ports, 1, devices, 1, operations, 2, gpio_scope).status
           == bdops::op_status_t::invalid_device);
    assert(fake.now() == 0 && fake.writes_attempted == 0);
    assert(bdops::validate_ops(devices, 1, operations, 65536, gpio_scope).status
           == bdops::op_status_t::invalid_op);
  }
  {
    auto operation = bdops::delay_ms(1);
    std::uint8_t invalid = 0xFF;
    std::memcpy(&operation, &invalid, 1);
    assert(bdops::validate_ops(devices, 1, &operation, 1, gpio_scope).status
           == bdops::op_status_t::invalid_op);
  }
  {
    const auto operation = bdops::i2c_write8(1, 0, 0);
    assert(bdops::validate_ops(devices, 1, &operation, 1, gpio_scope).status
           == bdops::op_status_t::invalid_device);
  }
  {
    const bdops::i2c_device_t invalid_device[] = { { 400000, 0, 0x34, 0, 2, 0 } };
    const auto operation = bdops::i2c_write8(0, 0, 0);
    assert(bdops::validate_ops(invalid_device, 1, &operation, 1, gpio_scope).status
           == bdops::op_status_t::invalid_device);
  }
  {
    const bdops::i2c_device_t invalid_device[] = { { 400000, 0, 0x34, 0, 1, 0x80 } };
    const auto operation = bdops::i2c_write8(0, 0, 0);
    assert(bdops::validate_ops(invalid_device, 1, &operation, 1, gpio_scope).status
           == bdops::op_status_t::invalid_device);
  }
  {
    const auto zero = bdops::i2c_masked8(0, 0, 0, 0);
    const auto outside = bdops::i2c_masked8(0, 0, 0x80, 0x01);
    assert(bdops::validate_ops(devices, 1, &zero, 1, gpio_scope).status
           == bdops::op_status_t::invalid_mask);
    assert(bdops::validate_ops(devices, 1, &outside, 1, gpio_scope).status
           == bdops::op_status_t::invalid_mask);
  }
  {
    const auto outside = bdops::gpio_write_high(40);
    const auto absent = bdops::gpio_write_high(6);
    assert(bdops::validate_ops(devices, 1, &outside, 1, gpio_scope).status
           == bdops::op_status_t::invalid_gpio);
    assert(bdops::validate_ops(devices, 1, &absent, 1, gpio_scope).status
           == bdops::op_status_t::invalid_gpio);
  }
}

static void test_i2c_execution()
{
  {
    fake_t fake;
    const bdops::op_t operations[] = { bdops::i2c_write16le(0, 0x25, 1000) };
    assert(bdops::run_ops(ports, 1, devices, 1, operations, 1, gpio_scope).status
           == bdops::op_status_t::ok);
    assert(fake.writes16.size() == 1 && fake.writes16[0].addr == 0x34);
    assert(fake.writes16[0].reg == 0x25 && fake.writes16[0].value == 1000);
  }
  {
    fake_t fake;
    fake.registers[std::make_pair(0x34, 0x10)] = 0xA0;
    const bdops::op_t operations[] = { bdops::i2c_masked8(0, 0x10, 0x05, 0x0F) };
    const auto result = bdops::run_ops(ports, 1, devices, 1, operations, 1, gpio_scope);
    assert(result.status == bdops::op_status_t::ok && result.failed_index == 1);
    assert(fake.reads == 1 && fake.writes.size() == 1);
    assert(fake.writes[0].old_value == 0xA0 && fake.writes[0].new_value == 0xA5);
  }
  {
    fake_t fake;
    const bdops::op_t operations[] = { bdops::i2c_masked8(0, 0x10, 0xA5, 0xFF) };
    assert(bdops::run_ops(ports, 1, devices, 1, operations, 1, gpio_scope).status
           == bdops::op_status_t::ok);
    assert(fake.reads == 0 && fake.writes.size() == 1);
  }
  {
    fake_t fake;
    fake.read_failures = 1;
    const bdops::op_t operations[] = { bdops::i2c_bit_on(0, 0x10, 1) };
    const auto result = bdops::run_ops(ports, 1, devices, 1, operations, 1, gpio_scope);
    assert(result.status == bdops::op_status_t::i2c_nack && result.failed_index == 0);
    assert(fake.writes_attempted == 0);
  }
  {
    fake_t fake;
    fake.write_failures = 1;
    const bdops::op_t operations[] = {
      bdops::i2c_write8(0, 0x10, 1), bdops::i2c_write8(0, 0x11, 2),
    };
    const auto result = bdops::run_ops(ports, 1, devices, 1, operations, 2, gpio_scope);
    assert(result.status == bdops::op_status_t::i2c_nack && result.failed_index == 0);
    assert(fake.writes_attempted == 1 && fake.writes.empty());
  }
}

static void test_wait_and_gpio()
{
  {
    fake_t fake;
    fake.ready_failures = 2;
    const bdops::op_t operations[] = { bdops::i2c_wait_ready(0, 10, 3) };
    assert(bdops::run_ops(ports, 1, devices, 1, operations, 1, gpio_scope).status
           == bdops::op_status_t::ok);
    assert(fake.ready_attempts == 3 && fake.now() == 6);
  }
  {
    fake_t fake;
    fake.ready_failures = 10;
    const bdops::op_t operations[] = { bdops::i2c_wait_ready(0, 5, 3) };
    assert(bdops::run_ops(ports, 1, devices, 1, operations, 1, gpio_scope).status
           == bdops::op_status_t::timeout);
    assert(fake.now() == 5 && fake.ready_attempts == 2);
  }
  {
    fake_t fake;
    fake.ready_failures = 1;
    const bdops::op_t operations[] = { bdops::i2c_wait_ready(0, 0) };
    assert(bdops::run_ops(ports, 1, devices, 1, operations, 1, gpio_scope).status
           == bdops::op_status_t::timeout);
    assert(fake.ready_attempts == 0 && fake.now() == 0);
  }
  {
    fake_t fake;
    fake.ready_failures = 1;
    fake.ready_attempt_ms = 26;
    const bdops::op_t operations[] = { bdops::i2c_wait_ready(0, 5) };
    assert(bdops::run_ops(ports, 1, devices, 1, operations, 1, gpio_scope).status
           == bdops::op_status_t::timeout);
    assert(fake.ready_attempts == 1 && fake.now() == 26);
  }
  {
    fake_t fake;
    const bdops::op_t operations[] = {
      bdops::gpio_write_high(4), bdops::gpio_set_mode(4, bdops::gpio_mode_t::output),
      bdops::gpio_write_low(5), bdops::delay_ms(7),
    };
    assert(bdops::run_ops(ports, 1, devices, 1, operations, 4, gpio_scope).status
           == bdops::op_status_t::ok);
    assert(fake.gpios().size() == 3 && fake.now() == 7);
    assert(fake.gpios()[0].pin == 4 && fake.gpios()[0].value == 1);
    assert(fake.gpios()[1].pin == 4 && fake.gpios()[1].value == 100);
    assert(fake.gpios()[2].pin == 5 && fake.gpios()[2].value == 0);
  }
}

static void test_device_transient_nack_retry()
{
  {
    fake_t fake;
    fake.read_failures = 1;
    const bdops::op_t operation = bdops::i2c_bit_on(0, 0x10, 0x04);
    const auto result = bdops::run_ops(
      ports, 1, pmicops::pm1_devices, 1, &operation, 1, gpio_scope);
    assert(result.status == bdops::op_status_t::ok && result.failed_index == 1);
    // A masked-write retry begins again at the read, rather than replaying a
    // value computed by the failed attempt.
    assert(fake.reads == 2 && fake.writes_attempted == 1);
    assert(fake.writes.size() == 1 && fake.writes[0].new_value == 0x04);
    assert(fake.now() == 1);
  }
  {
    fake_t fake;
    fake.write_failures = 100;
    const bdops::op_t operations[] = {
      bdops::i2c_write8(0, 0x09, 0), bdops::i2c_write8(0, 0x0A, 0),
    };
    const auto result = bdops::run_ops(
      ports, 1, pmicops::pm1_devices, 1, operations, 2, gpio_scope);
    assert(result.status == bdops::op_status_t::timeout && result.failed_index == 0);
    assert(fake.writes_attempted == 21 && fake.writes.empty() && fake.now() == 20);
  }
}

template <std::size_t LegacyN, std::size_t NewN, std::size_t DeviceN>
static void assert_same_sequence(const legacy_write_t (&legacy)[LegacyN],
                                 const bdops::op_t (&converted)[NewN],
                                 const bdops::i2c_device_t (&device_table)[DeviceN],
                                 std::uint32_t frequency)
{
  static_assert(LegacyN == NewN, "operation count changed during conversion");
  for (std::size_t i = 0; i < LegacyN; ++i)
  {
    bdops::decoded_register_write_t write;
    assert(bdops::decode_register_write(converted[i], &write));
    assert(write.dev == 0 && write.dev < DeviceN);
    const auto write_mask = static_cast<std::uint8_t>(~legacy[i].keep) | legacy[i].value;
    assert(device_table[write.dev].addr == legacy[i].addr);
    assert(device_table[write.dev].freq_hz == frequency);
    assert(write.reg == legacy[i].reg);
    assert(write.value == (legacy[i].value & write_mask));
    assert(write.mask == write_mask);
  }
}

static void test_legacy_conversion()
{
  assert_same_sequence(legacy_power192, pmicops::power192,
                       pmicops::core2_devices, 400000);
  assert_same_sequence(legacy_power2101, pmicops::power2101,
                       pmicops::core2_devices, 400000);
  assert_same_sequence(legacy_reset192, pmicops::reset192,
                       pmicops::core2_devices, 400000);
  assert_same_sequence(legacy_release192, pmicops::release192,
                       pmicops::core2_devices, 400000);
  assert_same_sequence(legacy_reset2101, pmicops::reset2101,
                       pmicops::core2_devices, 400000);
  assert_same_sequence(legacy_release2101, pmicops::release2101,
                       pmicops::core2_devices, 400000);
  assert_same_sequence(legacy_sticks3, pmicops::sticks3_power_on,
                       pmicops::pm1_devices, 100000);
}

template <std::size_t N>
static std::uint8_t converted_mask(const bdops::op_t (&operations)[N], std::uint16_t reg)
{
  std::uint8_t mask = 0;
  for (std::size_t i = 0; i < N; ++i)
  {
    bdops::decoded_register_write_t write;
    if (bdops::decode_register_write(operations[i], &write) && write.reg == reg)
    {
      mask |= write.mask;
    }
  }
  return mask;
}

static void test_core2_restore_coverage()
{
  static const std::uint16_t restore192[] = { 0x12, 0x28, 0x92, 0x95, 0x96, 0x94 };
  static const std::uint8_t expected192[] = { 0x04, 0xF0, 0x07, 0x8D, 0x02, 0x02 };
  static const std::uint16_t restore2101[] = { 0x80, 0x82, 0x84, 0x90 };
  static const std::uint8_t expected2101[] = { 0x05, 0xFF, 0xFF, 0x0A };
  for (std::size_t i = 0; i < sizeof(restore192) / sizeof(restore192[0]); ++i)
  {
    const auto mask = converted_mask(pmicops::power192, restore192[i])
                    | converted_mask(pmicops::reset192, restore192[i])
                    | converted_mask(pmicops::release192, restore192[i]);
    assert(mask == expected192[i]);
  }
  for (std::size_t i = 0; i < sizeof(restore2101) / sizeof(restore2101[0]); ++i)
  {
    const auto mask = converted_mask(pmicops::power2101, restore2101[i])
                    | converted_mask(pmicops::reset2101, restore2101[i])
                    | converted_mask(pmicops::release2101, restore2101[i]);
    assert(mask == expected2101[i]);
  }
}

static bool run_sticks3_reads(fake_t& fake, std::uint32_t deadline)
{
  const auto& device = pmicops::pm1_devices[0];
  const std::uint16_t registers[] = { 0x00, 0x11 };
  for (auto reg : registers)
  {
    for (;;)
    {
      std::uint8_t value = 0;
      if (bdetect::io::i2c_read_reg8(ports[0], device.addr, reg, &value, device.freq_hz)) { break; }
      if (static_cast<std::int32_t>(fake.now() - deadline) >= 0) { return false; }
      bdetect::io::delay_ms(1);
    }
  }
  return true;
}

static void test_sticks3_retry_scopes()
{
  {
    fake_t fake;
    fake.read_failures = 3;
    assert(run_sticks3_reads(fake, 200));
    assert(fake.reads == 5 && fake.now() == 3);
  }
  {
    fake_t fake;
    fake.write_failures = 3;
    const bdops::retry_policy_t wake_policy { 200, 1 };
    const auto result = bdops::run_ops(
      ports, 1, pmicops::pm1_devices, 1,
      pmicops::sticks3_power_on,
      sizeof(pmicops::sticks3_power_on) / sizeof(pmicops::sticks3_power_on[0]),
      gpio_scope, &wake_policy);
    assert(result.status == bdops::op_status_t::ok && fake.now() == 3);
  }
  {
    fake_t fake;
    fake.write_failures = 300;
    const bdops::retry_policy_t wake_policy { 200, 1 };
    const auto result = bdops::run_ops(
      ports, 1, pmicops::pm1_devices, 1,
      pmicops::sticks3_power_on,
      sizeof(pmicops::sticks3_power_on) / sizeof(pmicops::sticks3_power_on[0]),
      gpio_scope, &wake_policy);
    // StickS3's caller-wide 200 ms wake deadline remains available to wake a
    // sleeping PM1. The policies share one retry loop rather than nesting.
    assert(result.status == bdops::op_status_t::timeout && result.failed_index == 0);
    assert(fake.writes_attempted == 201 && fake.now() == 200);
  }
}

static void test_pm1_family_sequences()
{
  {
    fake_t fake;
    static const std::int8_t pins[] = { 39 };
    const bdops::gpio_scope_t scope = { 49, pins, 1 };
    const auto result = bdops::run_ops(
      ports, 1, pmicops::pm1_family_devices, 2,
      pmicops::stopwatch_power_on,
      sizeof(pmicops::stopwatch_power_on) / sizeof(pmicops::stopwatch_power_on[0]), scope);
    assert(result.status == bdops::op_status_t::ok);
    assert(fake.writes.size() == 12 && fake.gpios().size() == 2 && fake.now() == 20);
    assert(fake.writes[0].addr == 0x6E && fake.writes[0].reg == 0x09);
    assert(fake.writes[3].addr == 0x4F && fake.writes[3].reg == 0x23);
    assert(fake.writes.back().addr == 0x4F && fake.writes.back().reg == 0x06);
    assert(fake.gpios()[0].pin == 39 && fake.gpios()[0].value == 100);
    assert(fake.gpios()[1].pin == 39 && fake.gpios()[1].value == 1);
  }
  {
    fake_t fake;
    static const std::int8_t pins[] = { 16 };
    const bdops::gpio_scope_t scope = { 49, pins, 1 };
    const auto result = bdops::run_ops(
      ports, 1, pmicops::pm1_family_devices, 2,
      pmicops::papermono_power_on,
      sizeof(pmicops::papermono_power_on) / sizeof(pmicops::papermono_power_on[0]), scope);
    assert(result.status == bdops::op_status_t::ok);
    assert(fake.writes.size() == 11 && fake.gpios().size() == 2 && fake.now() == 10);
    assert(fake.writes[0].addr == 0x6E && fake.writes[0].reg == 0x09);
    assert(fake.writes[3].addr == 0x4F && fake.writes[3].reg == 0x03);
    assert(fake.writes.back().addr == 0x4F && fake.writes.back().reg == 0x05);
    assert(fake.gpios()[0].pin == 16 && fake.gpios()[0].value == 100);
    assert(fake.gpios()[1].pin == 16 && fake.gpios()[1].value == 1);
  }
}

static void wait_finished(const bdops::i2c_device_t& device,
                          std::uint32_t elapsed, bool succeeded)
{
  auto& fake = *fake_t::active;
  assert(device.addr == 0x4F);
  ++fake.wait_notifications;
  fake.wait_elapsed = elapsed;
  fake.wait_succeeded = succeeded;
}

static void test_pm1_member_boot_wait()
{
  const unsigned limit = pmicops::ioe1_boot_timeout_ms;
  // IOE1 has been measured to need about 700 ms after a cold start.
  assert(limit >= 1000);
  const std::int8_t pins[] = { 39, 16 };
  const bdops::gpio_scope_t scope = { 49, pins, 2 };
  // Writes on success, and the writes and operation index where a timeout stops.
  const struct { bdops::op_list_t ops; unsigned writes, writes_before, wait_index; } sequences[] = {
    { bdops::list(pmicops::stopwatch_power_on), 12, 3, 5 },
    { bdops::list(pmicops::papermono_power_on), 11, 3, 5 },
    { bdops::list(pmicops::toughc5_power_on), 14, 0, 0 },
    { bdops::list(pmicops::corematrix_power_on), 6, 2, 2 },
  };
  for (const auto& sequence : sequences)
  {
    for (unsigned ready_at : { 0u, 230u, 700u, limit - 1, limit, limit + 1 })
    {
      fake_t fake;
      fake.check_ioe_wait = true;
      fake.ioe_ready_at = ready_at;
      const auto result = bdops::run_ops(ports, 1, pmicops::pm1_family_devices, 2,
                                        sequence.ops.data, sequence.ops.size, scope, nullptr,
                                        wait_finished);
      const bool success = ready_at < limit;
      assert((result.status == bdops::op_status_t::ok) == success);
      assert(fake.wait_notifications == 1 && fake.wait_succeeded == success);
      assert(fake.wait_elapsed == (success ? ready_at : limit));
      // PM1 writes precede the wait; no IOE1 access precedes readiness.
      assert(fake.writes.size() == (success ? sequence.writes : sequence.writes_before));
      if (!success) { assert(result.status == bdops::op_status_t::timeout && result.failed_index == sequence.wait_index); }
    }
  }
  // Shared devices do not add a boot wait to other PM1/IOE1 users.
  fake_t chain;
  chain.ready_failures = 1000;
  auto result = bdops::run_ops(ports, 1, pmicops::pm1_family_devices, 2,
                               pmicops::chaincaptain_power_on,
                               sizeof(pmicops::chaincaptain_power_on) / sizeof(pmicops::chaincaptain_power_on[0]),
                               scope, nullptr, wait_finished);
  assert(result.status == bdops::op_status_t::ok && chain.ready_attempts == 0 && chain.wait_notifications == 0);
  fake_t stick;
  stick.ready_failures = 1000;
  result = bdops::run_ops(ports, 1, pmicops::pm1_devices, 1,
                         pmicops::sticks3_power_on,
                         sizeof(pmicops::sticks3_power_on) / sizeof(pmicops::sticks3_power_on[0]),
                         scope, nullptr, wait_finished);
  assert(result.status == bdops::op_status_t::ok && stick.ready_attempts == 0 && stick.wait_notifications == 0);
}

static void test_pm1_ext_family_sequences()
{
  {
    fake_t fake;
    const bdops::gpio_scope_t scope = { 49, nullptr, 0 };
    assert(bdops::run_ops(
      ports, 1, pmicops::pm1_family_devices, 2,
      pmicops::chaincaptain_power_on,
      sizeof(pmicops::chaincaptain_power_on) / sizeof(pmicops::chaincaptain_power_on[0]),
      scope).status == bdops::op_status_t::ok);
    assert(fake.writes.size() == 8);
    assert(fake.writes[0].addr == 0x6E && fake.writes[0].reg == 0x09);
    assert(fake.writes[2].addr == 0x4F && fake.writes[2].reg == 0x23);
    assert(fake.writes.back().addr == 0x4F && fake.writes.back().reg == 0x03);
    assert(bdops::run_ops(
      ports, 1, pmicops::pm1_family_devices, 2,
      pmicops::chaincaptain_reset_assert, 1, scope).status == bdops::op_status_t::ok);
    bdetect::io::delay_ms(10);
    assert(bdops::run_ops(
      ports, 1, pmicops::pm1_family_devices, 2,
      pmicops::chaincaptain_reset_release, 1, scope).status == bdops::op_status_t::ok);
    bdetect::io::delay_ms(20);
    assert(fake.writes[8].reg == 0x05 && fake.writes[8].new_value == 0);
    assert(fake.writes[9].reg == 0x05 && fake.writes[9].new_value == 1);
    assert(fake.now() == 30);

    fake_t skipped;
    assert(bdops::run_ops(
      ports, 1, pmicops::pm1_family_devices, 2,
      pmicops::chaincaptain_reset_release, 1, scope).status == bdops::op_status_t::ok);
    bdetect::io::delay_ms(20);
    assert(skipped.writes.size() == 1 && skipped.writes[0].reg == 0x05);
    assert(skipped.writes[0].new_value == 1 && skipped.now() == 20);
  }
  {
    fake_t fake;
    static const std::int8_t pins[] = { 44 };
    const bdops::gpio_scope_t scope = { 49, pins, 1 };
    assert(bdops::run_ops(
      ports, 1, pmicops::pm1_devices, 1,
      pmicops::papercolor_power_on,
      sizeof(pmicops::papercolor_power_on) / sizeof(pmicops::papercolor_power_on[0]),
      scope).status == bdops::op_status_t::ok);
    assert(fake.writes.size() == 6 && fake.now() == 100 && fake.gpios().size() == 2);
    assert(fake.writes[1].reg == 0x16 && fake.writes[1].new_value == 0);
    assert(fake.writes[2].reg == 0x10 && fake.writes[2].new_value == 0x09);
    assert(fake.writes[3].reg == 0x13 && fake.writes[3].new_value == 0);
    assert(fake.writes[4].reg == 0x11 && fake.writes[4].new_value == 0x09);
    assert(fake.gpios()[0].pin == 44 && fake.gpios()[0].value == 100);
    assert(fake.gpios()[1].pin == 44 && fake.gpios()[1].value == 1);
  }
}

static void test_paper_family_sequences()
{
  fake_t fake;
  const bdops::gpio_scope_t scope = { 49, nullptr, 0 };
  assert(bdops::run_ops(
    ports, 1, pmicops::pm1_devices, 1,
    pmicops::paperdiy_power_on,
    sizeof(pmicops::paperdiy_power_on) / sizeof(pmicops::paperdiy_power_on[0]),
    scope).status == bdops::op_status_t::ok);
  // Legacy order: 0x09, 0x0A full writes, then GPIO2 function/direction/
  // push-pull/output bits, then a 10 ms settle; no SoC GPIO is touched.
  assert(fake.writes.size() == 6 && fake.gpios().empty() && fake.now() == 10);
  assert(fake.writes[0].addr == 0x6E && fake.writes[0].reg == 0x09 && fake.writes[0].new_value == 0);
  assert(fake.writes[1].reg == 0x0A && fake.writes[1].new_value == 0);
  assert(fake.writes[2].reg == 0x16 && fake.writes[2].new_value == 0);
  assert(fake.writes[3].reg == 0x10 && fake.writes[3].new_value == 0x04);
  assert(fake.writes[4].reg == 0x13 && fake.writes[4].new_value == 0);
  assert(fake.writes[5].reg == 0x11 && fake.writes[5].new_value == 0x04);
}

static void test_toughc5_sequences()
{
  const bdops::gpio_scope_t scope = { 29, nullptr, 0 };
  fake_t fake;
  assert(bdops::run_ops(
    ports, 1, pmicops::pm1_family_devices, 2,
    pmicops::toughc5_power_on,
    sizeof(pmicops::toughc5_power_on) / sizeof(pmicops::toughc5_power_on[0]),
    scope).status == bdops::op_status_t::ok);
  assert(fake.writes.size() == 14 && fake.now() == 10);
  assert(fake.writes[0].addr == 0x4F && fake.writes[0].reg == 0x05);
  assert(fake.writes[3].addr == 0x6E && fake.writes[3].reg == 0x06);
  assert(fake.writes[4].reg == 0x09 && fake.writes[5].reg == 0x0A);
  assert(fake.writes.back().addr == 0x6E && fake.writes.back().reg == 0x13);

  assert(bdops::run_ops(
    ports, 1, pmicops::pm1_family_devices, 2,
    pmicops::toughc5_reset_assert,
    sizeof(pmicops::toughc5_reset_assert) / sizeof(pmicops::toughc5_reset_assert[0]),
    scope).status == bdops::op_status_t::ok);
  assert(fake.writes.size() == 17 && fake.now() == 22);
  assert(fake.writes[14].addr == 0x4F && fake.writes[14].reg == 0x05);
  assert(fake.writes[15].addr == 0x4F && fake.writes[15].reg == 0x05);
  assert(fake.writes[16].addr == 0x6E && fake.writes[16].reg == 0x11);
  bdetect::io::delay_ms(2);
  assert(bdops::run_ops(
    ports, 1, pmicops::pm1_family_devices, 2,
    pmicops::toughc5_reset_release,
    sizeof(pmicops::toughc5_reset_release) / sizeof(pmicops::toughc5_reset_release[0]),
    scope).status == bdops::op_status_t::ok);
  bdetect::io::delay_ms(10);
  assert(fake.writes.back().addr == 0x6E && fake.writes.back().reg == 0x11);
  assert(fake.writes.back().new_value == 0x04 && fake.now() == 34);
}

static void test_corematrix_sequence()
{
  const bdops::gpio_scope_t scope = { 30, nullptr, 0 };
  fake_t fake;
  fake.registers[std::make_pair(0x4F, 0x13)] = 0xFF;
  fake.registers[std::make_pair(0x4F, 0x03)] = 0x01;
  fake.registers[std::make_pair(0x4F, 0x05)] = 0x80;
  assert(bdops::run_ops(
    ports, 1, pmicops::pm1_family_devices, 2,
    pmicops::corematrix_power_on,
    sizeof(pmicops::corematrix_power_on) / sizeof(pmicops::corematrix_power_on[0]),
    scope).status == bdops::op_status_t::ok);
  assert(fake.writes.size() == 6 && fake.now() == 20 && fake.gpios().empty());
  assert(fake.writes[0].addr == 0x6E && fake.writes[0].reg == 0x09 && fake.writes[0].new_value == 0);
  assert(fake.writes[1].addr == 0x6E && fake.writes[1].reg == 0x0A && fake.writes[1].new_value == 0);
  assert(fake.writes[2].addr == 0x4F && fake.writes[2].reg == 0x23 && fake.writes[2].new_value == 0);
  assert(fake.writes[3].addr == 0x4F && fake.writes[3].reg == 0x13 && fake.writes[3].new_value == 0xF7);
  assert(fake.writes[4].addr == 0x4F && fake.writes[4].reg == 0x03 && fake.writes[4].new_value == 0x09);
  assert(fake.writes[5].addr == 0x4F && fake.writes[5].reg == 0x05 && fake.writes[5].new_value == 0x88);
}

static void test_corep4x_sequence()
{
  const bdops::gpio_scope_t scope = { 55, nullptr, 0 };
  fake_t fake;
  assert(bdops::run_ops(
    ports, 1, pmicops::pm1_family_devices, 2,
    pmicops::corep4x_power_on,
    sizeof(pmicops::corep4x_power_on) / sizeof(pmicops::corep4x_power_on[0]),
    scope).status == bdops::op_status_t::ok);
  assert(fake.writes.size() == 13 && fake.writes16.size() == 2 && fake.now() == 150);
  assert(fake.writes[0].addr == 0x6E && fake.writes[0].reg == 0x09);
  assert(fake.writes[2].addr == 0x6E && fake.writes[2].reg == 0x06);
  assert(fake.writes[3].addr == 0x4F && fake.writes[3].reg == 0x23);
  assert(fake.writes16[0].addr == 0x4F && fake.writes16[0].reg == 0x25
      && fake.writes16[0].value == 1000);
  assert(fake.writes16[1].reg == 0x1B && fake.writes16[1].value == 0x8000);
}

static void test_tab5_sequence()
{
  const std::int8_t pins[] = { 23 };
  const bdops::gpio_scope_t scope = { 55, pins, 1 };
  fake_t fake;
  assert(bdops::run_ops(
    ports, 1, pmicops::tab5_devices, 2,
    pmicops::tab5_power_on,
    sizeof(pmicops::tab5_power_on) / sizeof(pmicops::tab5_power_on[0]),
    scope).status == bdops::op_status_t::ok);
  assert(fake.writes.size() == 14 && fake.writes16.empty() && fake.now() == 110);
  assert(fake.gpios().size() == 3);
  assert(fake.gpios()[0].pin == 23 && fake.gpios()[0].value == 100);
  assert(fake.gpios()[1].pin == 23 && fake.gpios()[1].value == 1);
  assert(fake.gpios()[2].pin == 23 && fake.gpios()[2].value == 101);
  assert(fake.writes[0].addr == 0x43 && fake.writes[0].reg == 0x05
      && fake.writes[0].new_value == 0x46);
  assert(fake.writes[5].addr == 0x44 && fake.writes[5].reg == 0x03
      && fake.writes[5].new_value == 0xB9);
  assert(fake.writes[12].addr == 0x43 && fake.writes[12].reg == 0x03
      && fake.writes[12].new_value == 0x6F);
  assert(fake.writes[13].addr == 0x43 && fake.writes[13].reg == 0x05
      && fake.writes[13].new_value == 0x76);
}

static void test_nesson1_sequence()
{
  const bdops::gpio_scope_t scope = { 31, nullptr, 0 };
  fake_t fake;
  assert(bdops::run_ops(
    ports, 1, pmicops::nesson1_devices, 2,
    pmicops::nesson1_power_on,
    sizeof(pmicops::nesson1_power_on) / sizeof(pmicops::nesson1_power_on[0]),
    scope).status == bdops::op_status_t::ok);
  assert(fake.writes.size() == 13 && fake.gpios().empty() && fake.now() == 0);
  static const std::uint8_t expected[][3] = {
    { 0x44, 0x03, 0xC7 }, { 0x44, 0x07, 0x18 }, { 0x44, 0x05, 0x00 },
    { 0x44, 0x0D, 0x80 }, { 0x44, 0x0B, 0xFF }, { 0x44, 0x05, 0x82 },
    { 0x43, 0x03, 0xE0 }, { 0x43, 0x05, 0x80 }, { 0x43, 0x07, 0x1C },
    { 0x43, 0x0D, 0xC3 }, { 0x43, 0x0B, 0xC3 }, { 0x43, 0x09, 0x03 },
    { 0x43, 0x11, 0xFC },
  };
  for (std::size_t i = 0; i < 13; ++i)
  {
    assert(fake.writes[i].addr == expected[i][0]);
    assert(fake.writes[i].reg == expected[i][1]);
    assert(fake.writes[i].new_value == expected[i][2]);
  }
  assert(pmicops::nesson1_devices[0].flags == 0
      && pmicops::nesson1_devices[1].flags == 0);
}

static void test_all_descriptor_gpio_scopes()
{
  // Exhaustive list of descriptors whose operation lists touch SoC GPIOs.
  // These scopes mirror each descriptor's op_gpio_pins list.
  static const std::int8_t stopwatch_pins[] = { 39 };
  static const std::int8_t papermono_pins[] = { 16 };
  static const std::int8_t papercolor_pins[] = { 47, 44 };
  static const std::int8_t tab5_pins[] = { 23 };
  struct case_t
  {
    const bdops::i2c_device_t* devices;
    std::size_t device_count;
    const bdops::op_t* operations;
    std::size_t operation_count;
    bdops::gpio_scope_t scope;
  };
  const case_t cases[] = {
    { pmicops::pm1_family_devices, 2, pmicops::stopwatch_power_on,
      sizeof(pmicops::stopwatch_power_on) / sizeof(pmicops::stopwatch_power_on[0]),
      { 49, stopwatch_pins, 1 } },
    { pmicops::pm1_family_devices, 2, pmicops::papermono_power_on,
      sizeof(pmicops::papermono_power_on) / sizeof(pmicops::papermono_power_on[0]),
      { 49, papermono_pins, 1 } },
    { pmicops::pm1_devices, 1, pmicops::papercolor_power_on,
      sizeof(pmicops::papercolor_power_on) / sizeof(pmicops::papercolor_power_on[0]),
      { 49, papercolor_pins, 2 } },
    { pmicops::tab5_devices, 2, pmicops::tab5_power_on,
      sizeof(pmicops::tab5_power_on) / sizeof(pmicops::tab5_power_on[0]),
      { 55, tab5_pins, 1 } },
  };
  for (const auto& item : cases)
  {
    assert(bdops::validate_ops(item.devices, item.device_count,
                               item.operations, item.operation_count,
                               item.scope).status == bdops::op_status_t::ok);
  }

  const bdops::gpio_scope_t missing_tab5_scope = { 55, nullptr, 0 };
  const auto missing = bdops::validate_ops(
    pmicops::tab5_devices, 2, pmicops::tab5_power_on,
    sizeof(pmicops::tab5_power_on) / sizeof(pmicops::tab5_power_on[0]),
    missing_tab5_scope);
  assert(missing.status == bdops::op_status_t::invalid_gpio && missing.failed_index == 0);
}

static void test_dedicated_release_summary()
{
  const std::uint16_t samples[] = { 3, 4, 0, 3, bdetect::dedicated_release_no_high };
  std::uint8_t valid = 0;
  assert(bdetect::median_dedicated_release_samples(samples, 5, 256, &valid)
         == bdetect::dedicated_release_no_high);
  assert(valid == 4);
  const std::uint16_t complete[] = { 13, 15, 11, 14, 12 };
  assert(bdetect::median_dedicated_release_samples(complete, 5, 256, &valid) == 13);
  assert(valid == 5);

  bdetect::dedicated_release_result_t result;
  result.available = true;
  result.pin_count = 8;
  result.requested_samples = 9;
  result.reads = 256;
  result.cpu_hz = 240000000;
  result.total_cycles = 18524;  // 9 passes at about 8.04 cycles/read.
  const auto set_values = [&](std::uint16_t value)
  {
    for (std::uint8_t index = 0; index < result.pin_count; ++index)
    {
      result.valid_samples[index] = result.requested_samples;
      result.median_first_high[index] = value;
    }
  };
  set_values(6);
  auto summary = bdetect::summarize_dedicated_release(result, 260, 330);
  assert(summary.average_ns == 201 && summary.valid_pins == 8 && summary.pin_count == 8);
  assert(summary.band == bdetect::pin_release_band_t::short_release);

  set_values(10);
  summary = bdetect::summarize_dedicated_release(result, 260, 330);
  assert(summary.average_ns == 335 && summary.band == bdetect::pin_release_band_t::long_release);

  set_values(8);
  summary = bdetect::summarize_dedicated_release(result, 260, 330);
  assert(summary.average_ns == 268 && summary.band == bdetect::pin_release_band_t::ambiguous);

  result.valid_samples[3] = 8;
  summary = bdetect::summarize_dedicated_release(result, 260, 330);
  assert(summary.valid_pins == 7 && summary.band == bdetect::pin_release_band_t::ambiguous);
  result.valid_samples[3] = 9;
  summary = bdetect::summarize_dedicated_release(result, 330, 260);
  assert(summary.band == bdetect::pin_release_band_t::ambiguous);
}

static void test_i2c_bus_held_sda_recovery()
{
  using bdetect::i2c_bus_probe_detail::line_state_t;
  {
    const line_state_t samples[] = { { false, true }, { true, true } };
    int sampled = 0;
    int waited = 0;
    int recovered = 0;
    assert(bdetect::i2c_bus_probe_detail::probe_i2c_bus_present(
      [&]() { return samples[sampled++]; }, [&]() { ++waited; }, [&]() { ++recovered; }));
    assert(sampled == 2 && waited == 0 && recovered == 1);
  }
  {
    const line_state_t no_scl(false, false);
    int sampled = 0;
    int waited = 0;
    int recovered = 0;
    assert(!bdetect::i2c_bus_probe_detail::probe_i2c_bus_present(
      [&]() { ++sampled; return no_scl; }, [&]() { ++waited; }, [&]() { ++recovered; }));
    assert(sampled == 1 && waited == 0 && recovered == 0);
  }
  {
    const line_state_t samples[] = { { true, false, true }, { true, true } };
    int sampled = 0;
    int waited = 0;
    int recovered = 0;
    assert(bdetect::i2c_bus_probe_detail::probe_i2c_bus_present(
      [&]() { return samples[sampled++]; }, [&]() { ++waited; }, [&]() { ++recovered; }));
    assert(sampled == 2 && waited == 1 && recovered == 0);
  }
  {
    const line_state_t idle(true, true);
    int sampled = 0;
    int waited = 0;
    int recovered = 0;
    assert(bdetect::i2c_bus_probe_detail::probe_i2c_bus_present(
      [&]() { ++sampled; return idle; }, [&]() { ++waited; }, [&]() { ++recovered; }));
    assert(sampled == 1 && waited == 0 && recovered == 0);
  }
}

int main()
{
  static_assert(sizeof(bdops::op_t) <= 16, "source IR operation grew beyond its ROM budget");
  test_validation();
  test_i2c_execution();
  test_wait_and_gpio();
  test_device_transient_nack_retry();
  test_legacy_conversion();
  test_core2_restore_coverage();
  test_sticks3_retry_scopes();
  test_pm1_family_sequences();
  test_pm1_member_boot_wait();
  test_pm1_ext_family_sequences();
  test_paper_family_sequences();
  test_toughc5_sequences();
  test_corematrix_sequence();
  test_corep4x_sequence();
  test_tab5_sequence();
  test_nesson1_sequence();
  test_all_descriptor_gpio_scopes();
  test_dedicated_release_summary();
  test_i2c_bus_held_sda_recovery();
  return 0;
}
