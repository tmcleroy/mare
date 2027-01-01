-- SPDX-License-Identifier: GPL-3.0-only
-- Copyright (C) 2026 Tommy McLeroy. Part of MARE.
-- The core's sound unit (not included: see build.sh) given a log of register and RAM writes, each group between two samples.
-- Files in the folder it is run in: in.txt ("0 0 0" a sample, "1 PLACE VALUE" a register, "2 PLACE VALUE" a half word of RAM),
-- in.ram (512 KB); out.txt gets a line a sample: left, right, 1 if it asked for an interrupt.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;
library psx;

entity bench is end entity;

architecture arch of bench is
   signal clk1x, clk2x, idx, tog, tog2 : std_logic := '1';
   signal reset, ssreset, stop, ce, held : std_logic := '0';
   signal addr : unsigned(9 downto 0) := (others => '0');
   signal data : std_logic_vector(15 downto 0) := (others => '0');
   signal wr, tick, irq, late, irqSeen, irqClear, lateSeen : std_logic := '0';
   signal left, right : std_logic_vector(15 downto 0);
   signal dw, dr : std_logic_vector(31 downto 0) := (others => '0');
   signal da : std_logic_vector(18 downto 0);
   signal rnw, ena, done : std_logic := '0';
   signal pw : std_logic_vector(15 downto 0) := (others => '0');
   signal pa : std_logic_vector(18 downto 0) := (others => '0');
   signal preq : std_logic := '0';
begin
   clk1x <= not clk1x after 15 ns when stop = '0';
   clk2x <= not clk2x after 7500 ps when stop = '0';
   process (clk1x) begin if rising_edge(clk1x) then tog <= not tog; end if; end process;
   process (clk2x) begin
      if rising_edge(clk2x) then
         tog2 <= tog; idx <= '0';
         if tog2 = tog then idx <= '1'; end if;
      end if;
   end process;

   spu : entity psx.spu port map (
      clk1x => clk1x, clk2x => clk2x, clk2xIndex => idx, ce => ce, reset => reset,
      SPUon => '1', SPUIRQTrigger => '0', useSDRAM => '1', REPRODUCIBLESPUIRQ => '0', REPRODUCIBLESPUDMA => '0', REVERBOFF => '0',
      cpuPaused => held, spu_tick => tick, cd_left => x"0000", cd_right => x"0000", irqOut => irq, sound_timeout => late,
      sound_out_left => left, sound_out_right => right,
      bus_addr => addr, bus_dataWrite => data, bus_read => '0', bus_write => wr, bus_dataRead => open,
      spu_dmaRequest => open, dma_read => '0', dma_readdata => open, dma_write => '0', dma_writedata => x"0000",
      sdram_dataWrite => dw, sdram_Adr => da, sdram_be => open, sdram_rnw => rnw, sdram_ena => ena, sdram_dataRead => dr, sdram_done => done,
      mem_request => open, mem_BURSTCNT => open, mem_ADDR => open, mem_DIN => open, mem_BE => open, mem_WE => open, mem_RD => open,
      mem_ack => '0', mem_DOUT => (others => '0'), mem_DOUT_READY => '0',
      SS_reset => ssreset, loading_savestate => '0', SS_DataWrite => x"00000000", SS_Adr => (others => '0'), SS_wren => '0', SS_rden => '0',
      SS_DataRead => open, SS_idle => open,
      SS_RAM_dataWrite => pw, SS_RAM_Adr => pa, SS_RAM_request => preq, SS_RAM_rnw => '0', SS_RAM_dataRead => open, SS_RAM_done => open);

   process (clk1x) begin
      if rising_edge(clk1x) then
         if irq = '1' then irqSeen <= '1'; elsif irqClear = '1' then irqSeen <= '0'; end if;
         if late = '1' then lateSeen <= '1'; end if;
      end if;
   end process;

   memory : process
      type words is array (0 to 262143) of std_logic_vector(15 downto 0);
      type bytes is file of character;
      file f : bytes;
      variable m : words;
      variable c, d : character;
   begin
      file_open(f, "in.ram", read_mode);
      for i in words'range loop
         read(f, c); read(f, d);
         m(i) := std_logic_vector(to_unsigned(character'pos(d), 8)) & std_logic_vector(to_unsigned(character'pos(c), 8));
      end loop;
      file_close(f);
      loop
         wait until rising_edge(clk1x);
         done <= ena;
         if ena = '1' then
            if rnw = '1' then dr <= x"0000" & m(to_integer(unsigned(da(18 downto 1))));
            else m(to_integer(unsigned(da(18 downto 1)))) := dw(15 downto 0); end if;
         end if;
      end loop;
   end process;

   drive : process
      type bytes is file of character;
      file f : bytes;
      file fin, fout : text;
      variable l : line;
      variable kind, place, value : integer;
      variable c, d : character;
      variable samples : integer := 0;
      procedure clk is begin wait until rising_edge(clk1x); end procedure;
   begin
      ssreset <= '1'; reset <= '1'; clk; clk; ssreset <= '0';
      for i in 0 to 250 loop clk; end loop;
      reset <= '0'; clk;
      -- (the first 4 KB and the last 64 are memories inside the core)
      file_open(f, "in.ram", read_mode);
      for i in 0 to 262143 loop
         read(f, c); read(f, d);
         if i < 2048 or i >= 229376 then
            pa <= std_logic_vector(to_unsigned(i * 2, 19)); preq <= '1';
            pw <= std_logic_vector(to_unsigned(character'pos(d), 8)) & std_logic_vector(to_unsigned(character'pos(c), 8)); clk;
         end if;
      end loop;
      preq <= '0'; clk; clk;
      file_open(fin, "in.txt", read_mode); file_open(fout, "out.txt", write_mode);
      held <= '1'; ce <= '1';
      while not endfile(fin) loop
         readline(fin, l); read(l, kind); read(l, place); read(l, value);
         if kind = 0 then
            clk; held <= '0'; irqClear <= '1'; clk; irqClear <= '0';
            while tick = '0' loop clk; end loop;
            for i in 0 to 735 loop clk; end loop;
            held <= '1'; clk;
            write(l, to_integer(signed(left))); write(l, ' '); write(l, to_integer(signed(right)));
            if irqSeen = '1' then write(l, string'(" 1")); else write(l, string'(" 0")); end if;
            writeline(fout, l); samples := samples + 1;
         elsif kind = 1 then
            addr <= to_unsigned(place, 10); data <= std_logic_vector(to_unsigned(value, 16)); wr <= '1'; clk; wr <= '0'; clk;
         else -- (put straight into its RAM, with the unit held still)
            ce <= '0'; clk;
            pa <= std_logic_vector(to_unsigned(place, 19)); pw <= std_logic_vector(to_unsigned(value, 16)); preq <= '1'; clk; preq <= '0'; clk; clk;
            ce <= '1';
         end if;
      end loop;
      file_close(fout);
      report "samples " & integer'image(samples) & " late " & std_logic'image(lateSeen);
      stop <= '1';
      wait;
   end process;
end architecture;
