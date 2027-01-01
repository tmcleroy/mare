# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""The bench around the whole ZN-1 core: its entity's inputs are all tied off but the ones named here (the core as MiSTer runs it
with every speed-up off). bench.py CORE_FOLDER OUT.vhd"""
import re, sys
core, out = sys.argv[1:3]
text = re.sub(r'--.*', '', open(f'{core}/psx_mister.vhd', encoding='latin-1').read())
ports = text[text.index('port'):text.index('end entity')]
found = re.findall(r'(\w+)\s*:\s*(in|out|buffer)\s+([\w ]+(?:\([^)]*\))?)', ports)
own = {'clk1x': 'clk1', 'clk2x': 'clk2', 'clk3x': 'clk3', 'clkvid': 'clkvid', 'reset': 'reset', 'ram8mb': "'1'", 'SPUon': "'1'",
       'SPUSDRAM': "'1'", 'videoout_on': "'1'", 'increaseSSHeaderCount': "'1'", 'zn_dsw': 'x"FF"', 'zn_cat702_key': 'key(1)',
       'zn_cat702_key_b': 'key(2)', 'zn_platform': 'std_logic_vector(to_unsigned(PLATFORM, 4))',
       'ram_dataRead32': 'do32', 'ram_done': 'done', 'cache_wr': 'cache_wr', 'cache_data': 'cache_data', 'cache_addr': 'cache_addr',
       'dma_wr': 'dma_wr', 'dma_reqprocessed': 'taken', 'dma_data': 'dma_data', 'ram_dmafifo_read': 'fifo_read',
       'DDRAM_DOUT': 'dout', 'DDRAM_DOUT_READY': 'ready', 'spuram_dataRead': 's_do32', 'spuram_done': 's_done',
       'ram_refresh': 'refresh', 'ram_dataWrite': 'di', 'ram_Adr': 'address', 'ram_cntDMA': 'dmacnt', 'ram_be': 'be', 'ram_rnw': 'rnw',
       'ram_ena': 'req', 'ram_dma': 'dma', 'ram_cache': 'iscache', 'ram_dmafifo_adr': 'fifo_adr', 'ram_dmafifo_data': 'fifo_data',
       'ram_dmafifo_empty': 'fifo_empty', 'DDRAM_BURSTCNT': 'burst', 'DDRAM_ADDR': 'd_address', 'DDRAM_RD': 'd_rd', 'DDRAM_DIN': 'd_in',
       'DDRAM_BE': 'd_be', 'DDRAM_WE': 'd_we', 'spuram_dataWrite': 's_di', 'spuram_Adr': 's_address', 'spuram_be': 's_be',
       'spuram_rnw': 's_rnw', 'spuram_ena': 's_req'}
maps, signals = [], []
for name, way, kind in found:
    kind = kind.strip()
    if name in own:
        maps.append(f'{name} => {own[name]}')
        if way != 'in':
            signals.append(f'   signal {own[name]} : {kind};')
    elif way == 'in':
        wide = '(' in kind
        maps.append(f"{name} => " + ("0" if kind.startswith('integer') else "(others => '0')" if wide else "'0'"))
    else:
        maps.append(f'{name} => open')
open(out, 'w').write(f'''-- made by bench.py
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.env.all;
library psx;

entity bench is
   generic (MEMORY : string; PLATFORM : natural := 0; KEYA, KEYB : string; CLOCKS : natural := 1000000);
end entity;

architecture sim of bench is
   type two is array (1 to 2) of std_logic_vector(63 downto 0);
   function hex(s : string) return std_logic_vector is
      variable v : std_logic_vector(63 downto 0) := (others => '0');
      variable d : natural;
   begin
      for i in s'range loop
         d := character'pos(s(i)) - 48;
         if d > 9 then d := d - 39; end if;
         v := v(59 downto 0) & std_logic_vector(to_unsigned(d, 4));
      end loop;
      return v;
   end function;
   constant key : two := (hex(KEYA), hex(KEYB));
   signal clk1, clk2, clk3, clkvid : std_logic := '1';
   signal reset : std_logic := '1';
   signal do32, cache_data, dma_data, s_do32 : std_logic_vector(31 downto 0);
   signal done, dma_wr, taken, fifo_read, ready, s_done : std_logic;
   signal cache_wr : std_logic_vector(3 downto 0);
   signal cache_addr : std_logic_vector(7 downto 0);
   signal dout : std_logic_vector(63 downto 0);
{chr(10).join(signals)}
begin
   -- (six steps a clock: 33.8688 MHz, twice and three times that)
   process
      variable n : natural := 0;
   begin
      while n < CLOCKS loop
         for i in 0 to 11 loop
            if i mod 12 = 0 then clk1 <= '1'; elsif i mod 12 = 6 then clk1 <= '0'; end if;
            if i mod 6 = 0 then clk2 <= '1'; elsif i mod 6 = 3 then clk2 <= '0'; end if;
            if i mod 4 = 0 then clk3 <= '1'; elsif i mod 4 = 2 then clk3 <= '0'; end if;
            wait for 1 ns;
         end loop;
         n := n + 1;
         if n = 20 then reset <= '0'; end if;
      end loop;
      finish;
   end process;
   -- (53.693 MHz: 11 for every 7 clocks, as the GPU's)
   process begin
      wait for 7 * 6 ns / 11;
      clkvid <= not clkvid;
   end process;

   core : entity psx.psx_mister generic map (is_simu => '1') port map (
      {(',' + chr(10) + '      ').join(maps)});
   main : entity work.ram generic map (WORDS => 2**23, REFRESHES => true, FILENAME => MEMORY)
      port map (clk1, clk3, refresh, req, dma, iscache, rnw, address, dmacnt, be, di, do32, done, dma_wr, taken, cache_wr, cache_data, dma_data, cache_addr,
         fifo_adr, fifo_data, fifo_empty, fifo_read);
   sound : entity work.ram generic map (WORDS => 2**17, REFRESHES => false)
      port map (clk => clk1, clk3x => clk3, refresh => '0', req => s_req, dma => '0', iscache => '0', rnw => s_rnw, address => x"00" & s_address,
         dmacnt => "00", be => s_be, di => s_di, do32 => s_do32, done => s_done, fifo_adr => (others => '0'), fifo_data => (others => '0'), fifo_empty => '1');
   video : entity work.ddr port map (clk2, d_rd, d_we, burst, d_address, d_in, d_be, dout, ready);
end architecture;
''')
