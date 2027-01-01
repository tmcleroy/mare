// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Olivier Galibert, R. Belmont, hap
// Panasonic's MN10200 series, as the MN1020012A (the sound processor of Taito's Zoom board): MAME's
// src/devices/cpu/mn10200/mn10200.h and .cpp, cut loose from MAME for MARE. See THIRD_PARTY_NOTICES.md for the licence.
#pragma once

#include <cstdint>

namespace mare {

class Archive;
template <class Cpu> struct Translated;

// What is outside the chip: 24-bit addresses, little-endian. Its ROM and RAM are read by themselves (rom, ram).
struct Mn10200Bus {
	virtual ~Mn10200Bus() = default;
	virtual uint8_t Read8(uint32_t address) = 0;
	virtual uint16_t Read16(uint32_t address) = 0;
	virtual void Write8(uint32_t address, uint8_t data) = 0;
	virtual void Write16(uint32_t address, uint16_t data) = 0;
	virtual uint8_t PortRead(int port) = 0;
	virtual void PortWrite(int port, uint8_t data) = 0;
};

class Mn10200
{
public:
	explicit Mn10200(Mn10200Bus &bus) : m_bus(bus) {}
	const uint8_t *rom = nullptr; // 512 KB at 080000
	uint8_t *ram = nullptr;       // 128 KB at 400000
	uint64_t cycles = 0;          // (two of the crystal's clocks each)
	uint64_t translated = 0, interpreted = 0; // (of those, spent in each)

	void Reset();
	void RunTo(uint64_t until);
	// The pins IRQ0-IRQ3, asserted or not
	void SetIrq(int irqnum, int state);
	void Serialize(Archive &ar);
	uint32_t Pc() const { return m_pc; }

private:
	friend struct Translated<Mn10200>;
	bool m_native = false; // (the program is the one that was translated)
	uint64_t m_until = 0;
	// Translated code stops before the next instruction
	void SetPc(uint32_t pc) { m_pc = pc; }
	bool Stops() const { return cycles >= m_until || cycles >= m_nextTimer || m_possible_irq; }
	template <class Code> void One(Code code);
	template <class Code> void do_branch(Code code, int condition = 1);
	static constexpr int kTimers = 10, kGroups = 31;
	Mn10200Bus &m_bus;

	// The UINT32s are really UINT24
	uint32_t m_pc = 0;
	uint32_t m_d[4] = {};
	uint32_t m_a[4] = {};
	uint16_t m_psw = 0;
	uint16_t m_mdr = 0;

	// interrupts
	void take_irq(int level, int group);
	void check_irq();
	void check_ext_irq();
	void request_irq(int source);
	uint8_t m_icrl[kGroups] = {};
	uint8_t m_icrh[kGroups] = {};
	uint8_t m_nmicr = 0;
	uint8_t m_iagr = 0;
	uint8_t m_extmdl = 0;
	uint8_t m_extmdh = 0;
	bool m_possible_irq = false;

	// timers: when each runs out, the nearest, and the time a change to them is made at
	void refresh_timer(int tmr);
	void refresh_all_timers();
	int timer_tick_simple(int tmr);
	void simple_timer_cb(int tmr);
	void RunTimers();
	uint64_t m_timerAt[kTimers] = {};
	uint64_t m_nextTimer = ~uint64_t{0};
	uint64_t m_now = 0;

	struct
	{
		uint8_t mode;
		uint8_t base;
		uint8_t cur;
	} m_simple_timer[kTimers] = {};

	struct
	{
		uint8_t mode;
		uint8_t base;
		uint8_t cur;
	} m_prescaler[2] = {};

	// dma
	struct
	{
		uint32_t adr;
		uint32_t count;
		uint16_t iadr;
		uint8_t ctrll;
		uint8_t ctrlh;
		uint8_t irq;
	} m_dma[8] = {};

	// serial
	struct
	{
		uint8_t ctrll;
		uint8_t ctrlh;
		uint8_t buf;
		uint8_t recv;
	} m_serial[2] = {};

	// ports
	uint8_t m_pplul = 0;
	uint8_t m_ppluh = 0;
	uint8_t m_p3md = 0;
	uint8_t m_p4 = 0;

	struct
	{
		uint8_t out;
		uint8_t dir;
	} m_port[4] = {};

	// internal read/write
	uint8_t io_control_r(uint32_t offset);
	void io_control_w(uint32_t offset, uint8_t data);
	[[gnu::noinline]] uint8_t read_mem8(uint32_t address)
	{
		address &= 0xffffff;
		if (address - 0x80000 < 0x80000)
			return rom[address - 0x80000];
		if (address - 0x400000 < 0x20000)
			return ram[address - 0x400000];
		if (address - 0xfc00 < 0x400)
			return io_control_r(address - 0xfc00);
		return m_bus.Read8(address);
	}
	[[gnu::noinline]] uint16_t read_mem16(uint32_t address)
	{
		address &= 0xfffffe;
		if (address - 0x80000 < 0x80000)
			return static_cast<uint16_t>(rom[address - 0x80000] | rom[address - 0x7ffff] << 8);
		if (address - 0x400000 < 0x20000)
			return static_cast<uint16_t>(ram[address - 0x400000] | ram[address - 0x3fffff] << 8);
		if (address - 0xfc00 < 0x400)
		{
			const uint8_t low = io_control_r(address - 0xfc00);
			return static_cast<uint16_t>(low | io_control_r(address - 0xfbff) << 8);
		}
		return m_bus.Read16(address);
	}
	[[gnu::noinline]] uint32_t read_mem24(uint32_t address) { const uint32_t low = read_mem16(address); return low | static_cast<uint32_t>(read_mem8((address & ~1u) + 2)) << 16; }
	[[gnu::noinline]] void write_mem8(uint32_t address, uint8_t data)
	{
		address &= 0xffffff;
		if (address - 0x400000 < 0x20000)
			ram[address - 0x400000] = data;
		else if (address - 0xfc00 < 0x400)
			io_control_w(address - 0xfc00, data);
		else
			m_bus.Write8(address, data);
	}
	[[gnu::noinline]] void write_mem16(uint32_t address, uint16_t data)
	{
		address &= 0xfffffe;
		if (address - 0x400000 < 0x20000 || address - 0xfc00 < 0x400)
		{
			write_mem8(address, static_cast<uint8_t>(data));
			write_mem8(address + 1, static_cast<uint8_t>(data >> 8));
		}
		else
			m_bus.Write16(address, data);
	}
	[[gnu::noinline]] void write_mem24(uint32_t address, uint32_t data) { write_mem16(address, static_cast<uint16_t>(data)); write_mem8((address & ~1u) + 2, static_cast<uint8_t>(data >> 16)); }
public:
	uint8_t read_arg8(uint32_t address) { return read_mem8(address); }
	uint16_t read_arg16(uint32_t address) { return static_cast<uint16_t>(read_mem8(address) | read_mem8(address + 1) << 8); }
	uint32_t read_arg24(uint32_t address) { return read_arg16(address) | static_cast<uint32_t>(read_mem8(address + 2)) << 16; }
private:
	void change_pc(uint32_t pc) { m_pc = pc & 0xffffff; }

	// opcode helpers
	void illegal(uint8_t prefix, uint8_t op);
	uint32_t do_add(uint32_t a, uint32_t b, uint32_t c = 0);
	uint32_t do_sub(uint32_t a, uint32_t b, uint32_t c = 0);
	void test_nz16(uint16_t v);
	void do_jsr(uint32_t to, uint32_t ret);
};

} // namespace mare
