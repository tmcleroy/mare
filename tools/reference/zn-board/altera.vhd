-- SPDX-License-Identifier: GPL-3.0-only
-- Copyright (C) 2026 Tommy McLeroy. Part of MARE.
-- The one Altera part the ZN-1 core names directly, for its EEPROM and FRAM: a block of RAM, all FF at first
library ieee;
use ieee.std_logic_1164.all;

package altera_mf_components is
   component altsyncram is
      generic (operation_mode, outdata_reg_a, ram_block_type, read_during_write_mode_port_a, init_file, lpm_type : string := "";
         width_a, widthad_a, numwords_a, width_byteena_a, byte_size : natural := 8);
      port (clock0, wren_a : in std_logic; address_a : in std_logic_vector(widthad_a - 1 downto 0);
         byteena_a : in std_logic_vector(width_byteena_a - 1 downto 0); data_a : in std_logic_vector(width_a - 1 downto 0);
         q_a : out std_logic_vector(width_a - 1 downto 0));
   end component;
end package;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity altsyncram is
   generic (operation_mode, outdata_reg_a, ram_block_type, read_during_write_mode_port_a, init_file, lpm_type : string := "";
      width_a, widthad_a, numwords_a, width_byteena_a, byte_size : natural := 8);
   port (clock0, wren_a : in std_logic; address_a : in std_logic_vector(widthad_a - 1 downto 0);
      byteena_a : in std_logic_vector(width_byteena_a - 1 downto 0); data_a : in std_logic_vector(width_a - 1 downto 0);
      q_a : out std_logic_vector(width_a - 1 downto 0));
end entity;

architecture sim of altsyncram is
begin
   process (clock0)
      type store is array (0 to numwords_a - 1) of std_logic_vector(width_a - 1 downto 0);
      variable data : store := (others => (others => '1'));
      variable at : natural;
   begin
      if rising_edge(clock0) then
         at := to_integer(unsigned(address_a));
         if wren_a = '1' then
            for i in 0 to width_byteena_a - 1 loop
               if byteena_a(i) = '1' then
                  data(at)(i * 8 + 7 downto i * 8) := data_a(i * 8 + 7 downto i * 8);
               end if;
            end loop;
         end if;
         q_a <= data(at);
      end if;
   end process;
end architecture;
