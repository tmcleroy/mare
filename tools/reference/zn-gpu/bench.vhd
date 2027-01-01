-- SPDX-License-Identifier: GPL-3.0-only
-- Copyright (C) 2026 Tommy McLeroy. Part of MARE.
-- The console core's GPU (PSX_MiSTer, not included: see run.sh) given the words of a log, with a plain memory behind it.
-- Files in the folder it is run in: in.txt ("0 word" to GP0, "1 word" to GP1), in.vram, out.vram (1 MB, 16 bits a pixel).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;
library psx;

entity bench is end entity;

architecture arch of bench is
   signal clk1x, clk2x, clkvid, idx, tog, tog2 : std_logic := '1';
   signal reset, ssreset : std_logic := '0';
   signal addr : unsigned(3 downto 0) := (others => '0');
   signal data : std_logic_vector(31 downto 0) := (others => '0');
   signal wr, stop : std_logic := '0';
   signal busy, ready, rd, we : std_logic := '0';
   signal burst, be : std_logic_vector(7 downto 0);
   signal vaddr : std_logic_vector(27 downto 0);
   signal dout, din : std_logic_vector(63 downto 0) := (others => '0');
   signal dump, dumped : std_logic := '0';
begin
   clk1x  <= not clk1x after 15 ns when stop = '0';
   clk2x  <= not clk2x after 7500 ps when stop = '0';
   clkvid <= not clkvid after 9312 ps when stop = '0';
   process (clk1x) begin if rising_edge(clk1x) then tog <= not tog; end if; end process;
   process (clk2x) begin
      if rising_edge(clk2x) then
         tog2 <= tog; idx <= '0';
         if tog2 = tog then idx <= '1'; end if;
      end if;
   end process;

   gpu : entity psx.gpu port map (
      clk1x => clk1x, clk2x => clk2x, clk2xIndex => idx, clkvid => clkvid, ce => '1', reset => reset,
      savestate_busy => '0', ditherOff => '0', REPRODUCIBLEGPUTIMING => '0', isPal => '0', videoout_on => '0', fpscountOn => '0',
      pal60 => '0', noTexture => '0', textureFilter => "00", textureFilterStrength => "00", textureFilter2DOff => '0', render24 => '0', drawSlow => '0', oldGPU => '0',
      system_paused => '0', interlaced480pHack => '0', Gun1offscreen => '0', Gun2offscreen => '0', syncVideoOut => '0', syncInterlace => '0', debugmodeOn => '0',
      rotate180 => '0', fixedVBlank => '0', vCrop => "00", hCrop => '0', dither24 => '0',
      Gun1CrosshairOn => '0', Gun1X => x"00", Gun1Y_scanlines => "000000000",
      Gun2CrosshairOn => '0', Gun2X => x"00", Gun2Y_scanlines => "000000000",
      cdSlow => '0', errorOn => '0', errorEna => '0', errorCode => x"0", LBAOn => '0', LBAdisplay => x"00000",
      dmaOn => '0', bus_addr => addr, bus_dataWrite => data, bus_read => '0', bus_write => wr, bus_dataRead => open,
      DMA_GPU_waiting => '0', DMA_GPU_writeEna => '0', DMA_GPU_readEna => '1', DMA_GPU_write => x"00000000",
      vram_pause => '0', vram_BUSY => busy, vram_DOUT => dout, vram_DOUT_READY => ready, vram_BURSTCNT => burst,
      vram_ADDR => vaddr, vram_DIN => din, vram_BE => be, vram_WE => we, vram_RD => rd,
      loading_savestate => '0', SS_reset => ssreset, SS_DataWrite => x"00000000", SS_Adr => "000",
      SS_wren_GPU => '0', SS_wren_Timing => '0', SS_rden_GPU => '0', SS_rden_Timing => '0');

   memory : process
      type bytes is file of character;
      type words is array (0 to 262143) of std_logic_vector(31 downto 0);
      file f : bytes;
      variable m : words := (others => (others => '0'));
      variable c : character;
      variable a, n : integer;
      variable w : std_logic_vector(31 downto 0);
   begin
      file_open(f, "in.vram", read_mode);
      for i in words'range loop
         for b in 0 to 3 loop
            read(f, c);
            m(i)(b * 8 + 7 downto b * 8) := std_logic_vector(to_unsigned(character'pos(c), 8));
         end loop;
      end loop;
      file_close(f);
      loop
         wait until rising_edge(clk2x) or dump = '1';
         exit when dump = '1';
         if rd = '1' then
            a := to_integer(unsigned(vaddr(19 downto 3))) * 2;
            n := to_integer(unsigned(burst));
            wait until rising_edge(clk2x);
            for i in 0 to n - 1 loop
               dout <= m((a + i * 2 + 1) mod 262144) & m((a + i * 2) mod 262144);
               ready <= '1';
               wait until rising_edge(clk2x);
            end loop;
            ready <= '0';
         end if;
         if we = '1' then
            a := to_integer(unsigned(vaddr(19 downto 3))) * 2;
            for b in 0 to 7 loop
               if be(b) = '1' then
                  m(a + b / 4)((b mod 4) * 8 + 7 downto (b mod 4) * 8) := din(b * 8 + 7 downto b * 8);
               end if;
            end loop;
         end if;
      end loop;
      file_open(f, "out.vram", write_mode);
      for i in words'range loop
         for b in 0 to 3 loop
            write(f, character'val(to_integer(unsigned(m(i)(b * 8 + 7 downto b * 8)))));
         end loop;
      end loop;
      file_close(f);
      dumped <= '1';
      wait;
   end process;

   feed : process
      alias idle is << signal gpu.proc_idle : std_logic >>;
      alias empty is << signal gpu.fifoIn_Empty : std_logic >>;
      alias pipe is << signal gpu.pipeline_busy : std_logic >>;
      alias drained is << signal gpu.fifoOut_idle : std_logic >>;
      file f : text;
      variable l : line;
      variable port_n, quiet, count : integer := 0;
      variable word : std_logic_vector(31 downto 0);
      -- everything sent has been drawn and is in memory
      procedure settle is
      begin
         quiet := 0;
         while quiet < 12 loop
            wait until rising_edge(clk1x);
            if idle = '1' and empty = '1' and pipe = '0' and drained = '1' then quiet := quiet + 1; else quiet := 0; end if;
         end loop;
      end procedure;
   begin
      ssreset <= '1'; wait until rising_edge(clk1x); wait until rising_edge(clk1x); ssreset <= '0';
      reset <= '1'; for i in 0 to 9 loop wait until rising_edge(clk1x); end loop; reset <= '0';
      for i in 0 to 9 loop wait until rising_edge(clk1x); end loop;
      file_open(f, "in.txt", read_mode);
      while not endfile(f) loop
         readline(f, l); read(l, port_n); hread(l, word);
         if port_n = 1 then settle; addr <= x"4"; else
            while empty = '0' loop wait until rising_edge(clk1x); end loop;
            addr <= x"0";
         end if;
         data <= word; wr <= '1'; wait until rising_edge(clk1x); wr <= '0'; wait until rising_edge(clk1x);
         count := count + 1;
      end loop;
      settle;
      for i in 0 to 199 loop wait until rising_edge(clk1x); end loop;
      dump <= '1';
      wait until dumped = '1';
      report "words " & integer'image(count) & " time " & time'image(now);
      stop <= '1';
      std.env.finish;
   end process;
end architecture;
