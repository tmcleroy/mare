// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Olivier Galibert, R. Belmont, hap
// Panasonic's MN10200 series, as the MN1020012A: MAME's src/devices/cpu/mn10200/mn10200.cpp (written by Olivier Galibert, MAME
// conversion by R. Belmont), cut loose from MAME for MARE: the instructions, interrupts and inner registers are as they are
// there; the bus, the timers' clock and the saving are MARE's. See THIRD_PARTY_NOTICES.md for the licence.
#include "ops.h"
#include "../ops.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstring>
#include <new>

namespace mare {


namespace {
constexpr uint8_t kPort3Mask = 0x1F;
constexpr uint64_t kNever = ~uint64_t{0};
} // namespace

void Mn10200::Reset()
{
	Mn10200Bus &bus = m_bus;
	const uint8_t *const keptRom = rom;
	const uint64_t kept[2] = {translated, interpreted};
	uint8_t *const keptRam = ram;
	this->~Mn10200();
	new (this) Mn10200(bus);
	rom = keptRom;
	translated = kept[0];
	interpreted = kept[1];
	m_native = kMn10200Program.For([&](uint32_t a) { return rom[(a - 0x80000) & 0x7ffff]; });
	ram = keptRam;
	std::fill(m_timerAt, m_timerAt + kTimers, kNever);
	change_pc(0x80000);
	m_p4 = 0xf;
	write_mem16(0xfc00, 0x8000);
	write_mem16(0xfc02, 0x0737);
	// need to clear them twice since some rely on the value of others
	for (int i = 0; i < 2; i++)
		for (uint32_t address = 0xfc04; address < 0x10000; address++)
			write_mem16(address, 0);
	m_possible_irq = false;
}

void Mn10200::RunTimers()
{
	while (m_nextTimer <= cycles)
	{
		const int tmr = static_cast<int>(std::min_element(m_timerAt, m_timerAt + kTimers) - m_timerAt);
		m_now = m_timerAt[tmr];
		simple_timer_cb(tmr);
	}
	m_now = cycles;
}

void Mn10200::Serialize(Archive &ar)
{
	ar.Pod(cycles);
	ar.Pod(m_pc);
	ar.Pod(m_d);
	ar.Pod(m_a);
	ar.Pod(m_psw);
	ar.Pod(m_mdr);
	ar.Pod(m_icrl);
	ar.Pod(m_icrh);
	ar.Pod(m_nmicr);
	ar.Pod(m_iagr);
	ar.Pod(m_extmdl);
	ar.Pod(m_extmdh);
	ar.Pod(m_possible_irq);
	ar.Pod(m_timerAt);
	ar.Pod(m_nextTimer);
	ar.Pod(m_now);
	ar.Pod(m_simple_timer);
	ar.Pod(m_prescaler);
	ar.Pod(m_dma);
	ar.Pod(m_serial);
	ar.Pod(m_pplul);
	ar.Pod(m_ppluh);
	ar.Pod(m_p3md);
	ar.Pod(m_p4);
	ar.Pod(m_port);
}

void Mn10200::take_irq(int level, int group)
{
	cycles += 7;

	write_mem24(m_a[3] - 4, m_pc);
	write_mem16(m_a[3] - 6, m_psw);
	m_a[3] -= 6;
	change_pc(0x80008);
	m_psw = (m_psw & 0xf0ff) | (level << 8);
	m_iagr = group;
}

void Mn10200::check_irq()
{
	if (!m_nmicr && !(m_psw & FLAG_IE))
		return;

	int level = m_psw >> 8 & 7;
	int group = 0;

	// find highest valid level
	for (int i = 1; i < 11; i++)
	{
		if (m_icrl[i] >> 4 & m_icrh[i] & 0xf && (m_icrh[i] >> 4 & 7) < level)
		{
			level = m_icrh[i] >> 4 & 7;
			group = i;
		}
	}

	// take interrupt
	if (m_nmicr && group)
		take_irq(level, 0);
	else if (m_nmicr)
		take_irq(0, 0);
	else if (group)
		take_irq(level, group);

	return;
}

void Mn10200::check_ext_irq()
{
	for (int i = 0; i < 4; i++)
	{
		// active irq at low or high? (not edge triggered)
		if ((m_p4 >> i & 1) == (m_extmdl >> (i * 2) & 3))
			request_irq(32 + i);
	}

	m_possible_irq = true;
}

void Mn10200::request_irq(int source)
{
	if (source >= 0)
	{
		m_icrl[source >> 2] |= 1 << (4 + (source & 3));
		m_possible_irq = true;
	}
}

void Mn10200::SetIrq(int irqnum, int state)
{

	int pin = state ? 0 : 1;
	int old = m_p4 >> irqnum & 1;
	bool active = false;

	switch (m_extmdl >> (irqnum * 2) & 3)
	{
		// 'L' level
		case 0:
			active = (pin == 0);
			break;

		// 'H' level
		case 1:
			active = (pin == 1);
			break;

		// falling edge
		case 2:
			active = (pin == 0 && old == 1);
			break;

		// rising edge
		case 3:
			active = (pin == 1 && old == 0);
			break;
	}

	m_p4 &= ~(1 << irqnum);
	m_p4 |= pin << irqnum;

	if (active)
		request_irq(32 + irqnum);
}

//-------------------------------------------------
//  timers
//-------------------------------------------------

int Mn10200::timer_tick_simple(int tmr)
{
	int next = tmr + 1;

	// is it a cascaded timer, and enabled?
	if (next < kTimers && m_simple_timer[next].mode & 0x83 && (m_simple_timer[next].mode & 0x83) == 0x81)
	{
		// did it underflow?
		if (--m_simple_timer[next].cur == 0xff)
		{
			// cascaded underflow?
			if (timer_tick_simple(next) != 2)
			{
				m_simple_timer[next].cur = m_simple_timer[next].base;
				return 1;
			}
		}

		return 2;
	}
	else
	{
		// trigger irq
		request_irq(4 + tmr);

		return 0;
	}
}

void Mn10200::refresh_timer(int tmr)
{
	// 0: external pin
	// 1: cascaded (handled elsewhere)
	// 2: prescaler 0
	// 3: prescaler 1
	int p = m_simple_timer[tmr].mode & 1;

	// enabled, and source is prescaler?
	if ((m_simple_timer[tmr].mode & 0x82) == 0x82 && m_prescaler[p].mode & 0x80)
	{
		const uint64_t period = uint64_t{1} * (m_prescaler[p].base + 1) * (m_simple_timer[tmr].cur + 1);
		m_timerAt[tmr] = m_now + period;
	}
	else
	{
		m_timerAt[tmr] = kNever;
	}
	m_nextTimer = *std::min_element(m_timerAt, m_timerAt + kTimers);
}

void Mn10200::refresh_all_timers()
{
	for (int tmr = 0; tmr < kTimers; tmr++)
		refresh_timer(tmr);
}

void Mn10200::simple_timer_cb(int tmr)
{
	// handle our expiring and also tick our cascaded children
	if (timer_tick_simple(tmr) == 2)
		m_simple_timer[tmr].cur = 0xff; // cascaded and no underflow occurred
	else
		m_simple_timer[tmr].cur = m_simple_timer[tmr].base;

	// refresh this timer
	refresh_timer(tmr);
}

//-------------------------------------------------
//  opcode helpers
//-------------------------------------------------

void Mn10200::illegal(uint8_t prefix, uint8_t op)
{
	m_nmicr |= 2;
}

uint32_t Mn10200::do_add(uint32_t a, uint32_t b, uint32_t c)
{
	uint32_t r = (a & 0xffffff) + (b & 0xffffff) + c;

	m_psw &= 0xff00;
	if ((a^r) & (b^r) & 0x00800000)
		m_psw |= FLAG_VX;
	if (r & 0x01000000)
		m_psw |= FLAG_CX;
	if (r & 0x00800000)
		m_psw |= FLAG_NX;
	if ((r & 0x00ffffff) == 0)
		m_psw |= FLAG_ZX;
	if ((a^r) & (b^r) & 0x00008000)
		m_psw |= FLAG_VF;
	if (((a & 0xffff) + (b & 0xffff) + c) & 0x00010000)
		m_psw |= FLAG_CF;
	if (r & 0x00008000)
		m_psw |= FLAG_NF;
	if ((r & 0x0000ffff) == 0)
		m_psw |= FLAG_ZF;

	return r;
}

uint32_t Mn10200::do_sub(uint32_t a, uint32_t b, uint32_t c)
{
	uint32_t r = (a & 0xffffff) - (b & 0xffffff) - c;

	m_psw &= 0xff00;
	if ((a^b) & (a^r) & 0x00800000)
		m_psw |= FLAG_VX;
	if (r & 0x01000000)
		m_psw |= FLAG_CX;
	if (r & 0x00800000)
		m_psw |= FLAG_NX;
	if ((r & 0x00ffffff) == 0)
		m_psw |= FLAG_ZX;
	if ((a^b) & (a^r) & 0x00008000)
		m_psw |= FLAG_VF;
	if (((a & 0xffff) - (b & 0xffff) - c) & 0x00010000)
		m_psw |= FLAG_CF;
	if (r & 0x00008000)
		m_psw |= FLAG_NF;
	if ((r & 0x0000ffff) == 0)
		m_psw |= FLAG_ZF;

	return r;
}

void Mn10200::test_nz16(uint16_t v)
{
	m_psw &= 0xfff0;
	if (v & 0x8000)
		m_psw |= FLAG_NF;
	if (v == 0)
		m_psw |= FLAG_ZF;
}

void Mn10200::do_jsr(uint32_t to, uint32_t ret)
{
	m_a[3] -= 4;
	write_mem24(m_a[3], ret);
	change_pc(to);
}

//-------------------------------------------------
//  execute loop
//-------------------------------------------------

#ifdef R3000_WATCH
FoundCode mn10200Found;
#endif

void Mn10200::RunTo(uint64_t until)
{
	m_until = until;
	while (cycles < until)
	{
		// internal peripheral, external pin, or prev instruction may have changed irq state
		if (cycles >= m_nextTimer)
			RunTimers();
		while (m_possible_irq)
		{
			m_possible_irq = false;
			check_irq();
		}

		const uint64_t from = cycles;
		if (m_native)
		{
			kMn10200Program.run(*this);
			if (cycles != from)
			{
				translated += cycles - from;
				continue;
			}
		}
#ifdef R3000_WATCH
		FoundOne one{m_pc};
		One(Watched<Mn10200>{&one});
		mn10200Found.Add(*this, one, m_pc);
#else
		One(FromMemory{});
#endif
		interpreted += cycles - from;
	}
}

//-------------------------------------------------
//  internal i/o
//-------------------------------------------------

void Mn10200::io_control_w(uint32_t offset, uint8_t data)
{
	m_now = cycles;
	switch (offset)
	{
		case 0x000:
			break;

		case 0x001:
			break;

		case 0x002: case 0x003: // Memory control
			break;

		case 0x030: case 0x031: // Memory mode reg 0
		case 0x032: case 0x033: // Memory mode reg 1
		case 0x034: case 0x035: // Memory mode reg 2
		case 0x036: case 0x037: // Memory mode reg 3
			break;

		// irq control
		// group 0, NMI control
		case 0x040:
			m_nmicr &= data; // nmi ack
			break;
		case 0x041:
			break;

		// group 1-10, maskable irq control
		case 0x042: case 0x044: case 0x046: case 0x048: case 0x04a:
		case 0x04c: case 0x04e: case 0x050: case 0x052: case 0x054:
			m_icrl[(offset & 0x3f) >> 1] &= data; // irq ack

			// external irqs might still be active
			check_ext_irq();
			break;

		case 0x043: case 0x045: case 0x047: case 0x049: case 0x04b:
		case 0x04d: case 0x04f: case 0x051: case 0x053: case 0x055:
			m_icrh[(offset & 0x3f) >> 1] = data;
			m_possible_irq = true;
			break;

		// external irq control
		case 0x056:
			m_extmdl = data;
			check_ext_irq();
			break;
		case 0x057:
			m_extmdh = data & 3;
			break;

		case 0x100: case 0x101: // DRAM control reg
		case 0x102: case 0x103: // Refresh counter
			break;

		case 0x180: case 0x190:
		{
			int ser = (offset-0x180) >> 4;
			// const char *parity[8] = { "no", "1", "2", "3", "l", "h", "even", "odd" };
			// const char *source[4] = { "sbt0", "timer 8", "2", "timer 9" };
			m_serial[ser].ctrll = data;

			//			break;
		}

		case 0x181: case 0x191:
		{
			int ser = (offset-0x180) >> 4;
			m_serial[ser].ctrlh = data;
			//			break;
		}

		case 0x182: case 0x192:
		{
			int ser = (offset-0x180) >> 4;
			m_serial[ser].buf = data;
			break;
		}

		case 0x1a0:
			break;

		case 0x1a1:
			break;

		// 8-bit timers
		// timer base
		case 0x210: case 0x211: case 0x212: case 0x213: case 0x214:
		case 0x215: case 0x216: case 0x217: case 0x218: case 0x219:
			m_simple_timer[offset & 0xf].base = data;
			break;

		// prescaler base
		case 0x21a: case 0x21b:
			m_prescaler[offset & 1].base = data;
			break;

		// timer mode
		case 0x220: case 0x221: case 0x222: case 0x223: case 0x224:
		case 0x225: case 0x226: case 0x227: case 0x228: case 0x229:
			m_simple_timer[offset & 0xf].mode = data & 0xc3;

			// reload
			if (data & 0x40)
				m_simple_timer[offset & 0xf].cur = m_simple_timer[offset & 0xf].base;

			refresh_timer(offset & 0xf);
			break;

		// prescaler mode
		case 0x22a: case 0x22b:
			m_prescaler[offset & 1].mode = data & 0xc0;

			// reload
			if (data & 0x40)
				m_prescaler[offset & 1].cur = m_prescaler[offset & 1].base;

			refresh_all_timers();
			break;

		case 0x230: case 0x240: case 0x250:
		{
			// const char *modes[4] = { "single", "double", "ioa", "iob" };
			// const char *sources[8] = { "pres.0", "pres.1", "iob", "sysclk", "*4", "*1", "6", "7" };
			// printf("MN10200: Timer %d comp=%s on_1=%s on_match=%s phase=%s source=%s\n",
			//     10 + ((offset-0x230) >> 4),
			//     modes[data >> 6], data & 0x20 ? "cleared" : "not cleared",  data & 0x10 ? "cleared" : "not cleared",
			//     data & 8 ? "tff" : "rsff", sources[data & 7]);
			break;
		}

		case 0x231: case 0x241: case 0x251:
		{
			// const char *modes[4] = { "up", "down", "up on ioa", "up on iob" };
			// printf("MN10200: Timer %d %s ff=%s op=%s ext_trig=%s %s\n",
			// 10 + ((offset-0x230) >> 4),
			// data & 0x80 ? "enable" : "disable", data & 0x40 ? "operate" : "clear",
			// modes[(data >> 4) & 3], data & 2 ? "on" : "off", data & 1 ? "one-shot" : "repeat");

			break;
		}

		case 0x234: case 0x244: case 0x254:
			break;

		case 0x235: case 0x245: case 0x255:
			break;

		case 0x236: case 0x246: case 0x256:
			break;

		case 0x237: case 0x247: case 0x257:
			break;

		case 0x238: case 0x248: case 0x258:
			break;

		case 0x239: case 0x249: case 0x259:
			break;

		case 0x23a: case 0x24a: case 0x25a:
			break;

		case 0x23b: case 0x24b: case 0x25b:
			break;

		case 0x260: case 0x261:
		{
			// const char *mode[4] = { "sysbuf", "4-phase", "4-phase 1/2", "3" };
			//			break;
		}

		case 0x262:
			break;

		case 0x280: case 0x290: case 0x2a0: case 0x2b0: case 0x2c0: case 0x2d0: case 0x2e0: case 0x2f0:
		{
			int dma = (offset-0x280) >> 4;
			m_dma[dma].adr = (m_dma[dma].adr & 0x00ffff00) | data;
			break;
		}

		case 0x281: case 0x291: case 0x2a1: case 0x2b1: case 0x2c1: case 0x2d1: case 0x2e1: case 0x2f1:
		{
			int dma = (offset-0x280) >> 4;
			m_dma[dma].adr = (m_dma[dma].adr & 0x00ff00ff) | (data << 8);
			break;
		}

		case 0x282: case 0x292: case 0x2a2: case 0x2b2: case 0x2c2: case 0x2d2: case 0x2e2: case 0x2f2:
		{
			int dma = (offset-0x280) >> 4;
			m_dma[dma].adr = (m_dma[dma].adr & 0x0000ffff) | (data << 16);
			break;
		}

		case 0x283: case 0x293: case 0x2a3: case 0x2b3: case 0x2c3: case 0x2d3: case 0x2e3: case 0x2f3:
			break;

		case 0x284: case 0x294: case 0x2a4: case 0x2b4: case 0x2c4: case 0x2d4: case 0x2e4: case 0x2f4:
		{
			int dma = (offset-0x280) >> 4;
			m_dma[dma].count = (m_dma[dma].count & 0x00ffff00) | data;
			break;
		}

		case 0x285: case 0x295: case 0x2a5: case 0x2b5: case 0x2c5: case 0x2d5: case 0x2e5: case 0x2f5:
		{
			int dma = (offset-0x280) >> 4;
			m_dma[dma].count = (m_dma[dma].count & 0x00ff00ff) | (data << 8);
			break;
		}

		case 0x286: case 0x296: case 0x2a6: case 0x2b6: case 0x2c6: case 0x2d6: case 0x2e6: case 0x2f6:
		{
			int dma = (offset-0x280) >> 4;
			m_dma[dma].count = (m_dma[dma].count & 0x0000ffff) | (data << 16);
			break;
		}

		case 0x287: case 0x297: case 0x2a7: case 0x2b7: case 0x2c7: case 0x2d7: case 0x2e7: case 0x2f7:
			break;

		case 0x288: case 0x298: case 0x2a8: case 0x2b8: case 0x2c8: case 0x2d8: case 0x2e8: case 0x2f8:
		{
			int dma = (offset-0x280) >> 4;
			m_dma[dma].iadr = (m_dma[dma].iadr & 0xff00) | data;
			break;
		}

		case 0x289: case 0x299: case 0x2a9: case 0x2b9: case 0x2c9: case 0x2d9: case 0x2e9: case 0x2f9:
		{
			int dma = (offset-0x280) >> 4;
			m_dma[dma].iadr = (m_dma[dma].iadr & 0x00ff) | ((data & 3) << 8);
			break;
		}

		case 0x28a: case 0x29a: case 0x2aa: case 0x2ba: case 0x2ca: case 0x2da: case 0x2ea: case 0x2fa:
		{

			int dma = (offset-0x280) >> 4;
			m_dma[dma].ctrll = data;

			break;
		}

		case 0x28b: case 0x29b: case 0x2ab: case 0x2bb: case 0x2cb: case 0x2db: case 0x2eb: case 0x2fb:
		{
			int dma = (offset-0x280) >> 4;
			m_dma[dma].ctrlh = data;

			break;
		}

		case 0x28c: case 0x29c: case 0x2ac: case 0x2bc: case 0x2cc: case 0x2dc: case 0x2ec: case 0x2fc:
		{
			int dma = (offset-0x280) >> 4;
			m_dma[dma].irq = data & 7;
			break;
		}

		case 0x28d: case 0x29d: case 0x2ad: case 0x2bd: case 0x2cd: case 0x2dd: case 0x2ed: case 0x2fd:
			break;

		case 0x3b2:
			break;

		case 0x3b3:
			break;

		// ports
		// pull-up control
		case 0x3b0:
			m_pplul = data & 0x7f;
			break;
		case 0x3b1:
			m_ppluh = data & 0x3f;
			break;

		// outputs
		case 0x3c0:
			m_port[0].out = data;
			m_bus.PortWrite(0, static_cast<uint8_t>(m_port[0].out | (m_port[0].dir ^ 0xff)));
			break;
		case 0x264:
			m_port[1].out = data;
			m_bus.PortWrite(1, static_cast<uint8_t>(m_port[1].out | (m_port[1].dir ^ 0xff)));
			break;
		case 0x3c2:
			m_port[2].out = data & 0x0f;
			m_bus.PortWrite(2, static_cast<uint8_t>(m_port[2].out | (m_port[2].dir ^ 0x0f)));
			break;
		case 0x3c3:
			m_port[3].out = data & kPort3Mask;
			m_bus.PortWrite(3, static_cast<uint8_t>(m_port[3].out | (m_port[3].dir ^ kPort3Mask)));
			break;

		// directions (0=input, 1=output)
		case 0x3e0:
			m_port[0].dir = data;
			break;
		case 0x3e1:
			m_port[1].dir = data;
			break;
		case 0x3e2:
			m_port[2].dir = data & 0x0f;
			break;
		case 0x3e3:
			m_port[3].dir = data & kPort3Mask;
			break;

		// port 3 output mode
		case 0x3f3:
			m_p3md = data & 0x7f;
			break;

		default:
			break;
	}
}

uint8_t Mn10200::io_control_r(uint32_t offset)
{
	switch (offset)
	{
		// active irq group
		case 0x00e:
			return m_iagr << 1;
		case 0x00f:
			return 0;

		// irq control
		// group 0, NMI control
		case 0x040:
			return m_nmicr;
		case 0x041:
			return 0;

		// group 1-10, maskable irq control
		case 0x042: case 0x044: case 0x046: case 0x048: case 0x04a:
		case 0x04c: case 0x04e: case 0x050: case 0x052: case 0x054:
			// low 4 bits are a mask of IEN and IRF
			return (m_icrl[(offset & 0x3f) >> 1] & 0xf0) | (m_icrl[(offset & 0x3f) >> 1] >> 4 & m_icrh[(offset & 0x3f) >> 1]);

		case 0x043: case 0x045: case 0x047: case 0x049: case 0x04b:
		case 0x04d: case 0x04f: case 0x051: case 0x053: case 0x055:
			return m_icrh[(offset & 0x3f) >> 1];

		// external irq control
		case 0x056:
			return m_extmdl;
		case 0x057:
			return m_extmdh | (m_p4 << 4);

		case 0x180: case 0x190:
			return m_serial[(offset-0x180) >> 4].ctrll;

		case 0x181: case 0x191:
			return m_serial[(offset-0x180) >> 4].ctrlh;

		case 0x182: //case 0x192:
		{
			int ser = (offset-0x180) >> 4;
			return m_serial[ser].recv++;
		}

		case 0x183: //case 0x193:
			return 0x10;

		// 8-bit timers
		// timer counter (not accurate)
		case 0x200: case 0x201: case 0x202: case 0x203: case 0x204:
		case 0x205: case 0x206: case 0x207: case 0x208: case 0x209:
			return m_simple_timer[offset & 0xf].cur;

		// prescaler counter (not accurate)
		case 0x20a: case 0x20b:
			return m_prescaler[offset & 1].cur;

		// timer base
		case 0x210: case 0x211: case 0x212: case 0x213: case 0x214:
		case 0x215: case 0x216: case 0x217: case 0x218: case 0x219:
			return m_simple_timer[offset & 0xf].base;

		// prescaler base
		case 0x21a: case 0x21b:
			return m_prescaler[offset & 1].base;

		// timer mode
		case 0x220: case 0x221: case 0x222: case 0x223: case 0x224:
		case 0x225: case 0x226: case 0x227: case 0x228: case 0x229:
			return m_simple_timer[offset & 0xf].mode;

		// prescaler mode
		case 0x22a: case 0x22b:
			return m_prescaler[offset & 1].mode;

		case 0x28c: case 0x29c: case 0x2ac: case 0x2bc: case 0x2cc: case 0x2dc: case 0x2ec: case 0x2fc:
		{
			int dma = (offset-0x280) >> 4;
			return m_dma[dma].irq;
		}

		// ports
		// pull-up control
		case 0x3b0:
			return m_pplul;
		case 0x3b1:
			return m_ppluh;

		// outputs
		case 0x3c0:
			return m_port[0].out;
		case 0x264:
			return m_port[1].out;
		case 0x3c2:
			return m_port[2].out;
		case 0x3c3:
			return m_port[3].out;

		// inputs
		case 0x3d0:
			return m_bus.PortRead(0) | m_port[0].dir;
		case 0x3d1:
			return m_bus.PortRead(1) | m_port[1].dir;
		case 0x3d2:
			return (m_bus.PortRead(2) & 0x0f) | m_port[2].dir;
		case 0x3d3:
			return (m_bus.PortRead(3) & kPort3Mask) | m_port[3].dir;

		// directions (0=input, 1=output)
		case 0x3e0:
			return m_port[0].dir;
		case 0x3e1:
			return m_port[1].dir;
		case 0x3e2:
			return m_port[2].dir;
		case 0x3e3:
			return m_port[3].dir;

		// port 3 output mode
		case 0x3f3:
			return m_p3md;

		default:
			break;
	}

	return 0;
}

} // namespace mare
