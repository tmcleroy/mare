// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Olivier Galibert, R. Belmont, hap, superctr
// Zoom's ZSG-2, a player of 48 voices of packed samples with four outputs: MAME's src/devices/sound/zsg2.h and .cpp, cut loose
// from MAME for MARE. See THIRD_PARTY_NOTICES.md for the licence.
#pragma once

#include <cstdint>

namespace mare {

class Archive;

class Zsg2
{
public:
	Zsg2();
	const uint8_t *rom = nullptr; // the samples
	uint32_t romSize = 0;

	void Reset();
	// By 16-bit registers, 000-3FF
	uint16_t Read(uint32_t offset);
	void Write(uint32_t offset, uint16_t data);
	// One sample of each output (its clock / 768): reverb, chorus, left, right
	void Step(int32_t (&out)[4]);
	void Serialize(Archive &ar);

private:
	static constexpr uint16_t STATUS_ACTIVE = 0x8000;

	// 16 registers per channel, 48 channels
	struct zchan
	{
		uint16_t v[16];
		uint16_t status;
		uint32_t cur_pos;
		uint32_t step_ptr;
		uint32_t step;
		uint32_t start_pos;
		uint32_t end_pos;
		uint32_t loop_pos;
		uint32_t page;

		uint16_t vol;
		uint16_t vol_initial;
		uint16_t vol_target;
		int16_t vol_delta;

		uint16_t output_cutoff;
		uint16_t output_cutoff_initial;
		uint16_t output_cutoff_target;
		int16_t output_cutoff_delta;

		int32_t emphasis_filter_state;
		int32_t output_filter_state;

		uint8_t output_gain[4]; // Attenuation for output channels
		int16_t samples[5]; // +1 history
	};

	uint16_t m_gain_tab[256] = {};
	uint16_t m_reg[32] = {};
	zchan m_chan[48] = {};
	uint32_t m_sample_count = 0;
	uint32_t m_read_address = 0;

	uint32_t read_memory(uint32_t offset) const;
	void chan_w(int ch, int reg, uint16_t data);
	uint16_t chan_r(int ch, int reg);
	void control_w(int reg, uint16_t data);
	uint16_t control_r(int reg);
	void filter_samples(zchan *ch);
	int16_t get_ramp(uint8_t val);
	uint16_t ramp(uint16_t current, uint16_t target, int16_t delta);
};

} // namespace mare
