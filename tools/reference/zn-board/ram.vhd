-- SPDX-License-Identifier: GPL-3.0-only
-- Copyright (C) 2026 Tommy McLeroy. Part of MARE.
-- Stand-ins for the memories around the ZN-1 core. Their waits are those of its author's own simulation (sdram_model3x and
-- ddrram_model in PSX_MiSTer/sim/system), so the core's timing is the one it was tuned to a console with.

-- The SDRAM: a read's word seven fast clocks after it is taken, a write two, the chip's refresh every 780
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity ram is
   generic (WORDS : natural; REFRESHES : boolean; FILENAME : string := "");
   port (
      clk, clk3x, refresh, req, dma, iscache, rnw : in std_logic;
      address : in std_logic_vector(26 downto 0);
      dmacnt : in std_logic_vector(1 downto 0);
      be : in std_logic_vector(3 downto 0);
      di : in std_logic_vector(31 downto 0);
      do32 : out std_logic_vector(31 downto 0) := (others => '0');
      done, dma_wr, taken : buffer std_logic := '0';
      cache_wr : out std_logic_vector(3 downto 0) := (others => '0');
      cache_data, dma_data : out std_logic_vector(31 downto 0) := (others => '0');
      cache_addr : out std_logic_vector(7 downto 0) := (others => '0');
      fifo_adr : in std_logic_vector(22 downto 0);
      fifo_data : in std_logic_vector(31 downto 0);
      fifo_empty : in std_logic;
      fifo_read : out std_logic := '0');
end entity;

architecture sim of ram is
   type four is array (0 to 3) of std_logic_vector(31 downto 0);
   signal got : four := (others => (others => '0')); -- (the last read's, from its address on, round its 1 KB row)
   signal toggle, toggle1, toggle2, third, done3, taken3, dma_done, dma_ack : std_logic := '0';
   signal odd : boolean := false;
   signal count, sent : natural range 0 to 3 := 0;
begin
   process (clk) begin
      if rising_edge(clk) then
         toggle <= not toggle;
         done <= done3;
         taken <= taken3;
         if done3 = '1' then
            do32 <= got(0);
            if odd then
               do32 <= x"00" & got(0)(31 downto 8);
            end if;
         end if;
         dma_wr <= '0';
         dma_ack <= '0';
         if dma_wr = '1' and sent < count then
            dma_wr <= '1';
            dma_data <= got(sent + 1);
            sent <= sent + 1;
         end if;
         if dma_done = '1' then
            dma_ack <= '1';
            dma_wr <= '1';
            dma_data <= got(0);
            sent <= 0;
         end if;
      end if;
   end process;

   process (clk3x)
      type store is array (natural range <>) of integer;
      type chars is file of character;
      variable data : store(0 to WORDS - 1) := (others => 0);
      variable loaded : boolean := false;
      file f : chars;
      variable c : character;
      variable w : unsigned(31 downto 0);
      variable n, base : natural;
      variable wait_for, age, since : natural := 0; -- clocks until idle; of a read, since it was taken; since a refresh
      variable reading, queued, refreshing, last_refresh, for_cache, for_dma, more : boolean := false;
      variable row : std_logic_vector(12 downto 0);

      procedure put(at : natural; mask : std_logic_vector(3 downto 0); value : std_logic_vector(31 downto 0)) is
         variable v : std_logic_vector(31 downto 0) := std_logic_vector(to_signed(data(at mod WORDS), 32));
      begin
         for i in 0 to 3 loop
            if mask(i) = '1' then
               v(i * 8 + 7 downto i * 8) := value(i * 8 + 7 downto i * 8);
            end if;
         end loop;
         data(at mod WORDS) := to_integer(signed(v));
      end procedure;
   begin
      if not loaded then
         loaded := true;
         if FILENAME'length > 0 then
            file_open(f, FILENAME, read_mode);
            n := 0;
            while not endfile(f) loop
               for i in 0 to 3 loop
                  read(f, c);
                  w(i * 8 + 7 downto i * 8) := to_unsigned(character'pos(c), 8);
               end loop;
               data(n) := to_integer(signed(w));
               n := n + 1;
            end loop;
            file_close(f);
         end if;
      end if;
      if rising_edge(clk3x) then
         toggle1 <= toggle;
         toggle2 <= toggle1;
         third <= '0';
         if toggle2 = toggle then
            third <= '1';
         end if;
         if done = '1' then done3 <= '0'; end if;
         if dma_ack = '1' then dma_done <= '0'; end if;
         if taken = '1' then taken3 <= '0'; end if;
         cache_wr <= (others => '0');
         fifo_read <= '0';
         if third = '1' and req = '1' then queued := true; end if;
         if refresh = '1' and not last_refresh then refreshing := true; end if;
         last_refresh := refresh = '1';
         if since < 1000 then since := since + 1; end if;

         if reading then
            age := age + 1;
            if age = 6 then
               for i in 0 to 3 loop
                  got(i) <= std_logic_vector(to_signed(data((base / 256 * 256 + (base + i) mod 256) mod WORDS), 32));
               end loop;
            elsif age = 7 and for_dma then
               dma_done <= '1';
            elsif age = 7 and not for_cache then
               done3 <= '1';
            elsif age = 9 and for_cache then
               done3 <= '1';
            end if;
            if for_cache and age >= 8 and age mod 2 = 0 then
               if (age - 8) / 2 + base mod 4 < 4 then
                  cache_wr((age - 8) / 2 + base mod 4) <= '1';
               end if;
               cache_data <= got((age - 8) / 2);
            end if;
            if age = 14 then reading := false; end if;
         end if;

         if wait_for > 0 then
            wait_for := wait_for - 1;
            if more and wait_for = 2 then -- (a store of the DMA in the same row goes at once)
               more := false;
               if fifo_empty = '0' and fifo_adr(22 downto 10) = row then
                  put(to_integer(unsigned(fifo_adr(22 downto 2))), "1111", fifo_data);
                  fifo_read <= '1';
                  more := true;
                  wait_for := 4;
               end if;
            end if;
         end if;
         if wait_for = 0 then
            if REFRESHES and (refreshing or since > 780) then
               refreshing := false;
               since := 0;
               wait_for := 7;
            elsif fifo_empty = '0' then
               put(to_integer(unsigned(fifo_adr(22 downto 2))), "1111", fifo_data);
               row := fifo_adr(22 downto 10);
               fifo_read <= '1';
               more := true;
               wait_for := 6;
            elsif (req = '1' or queued) and rnw = '0' then
               put(to_integer(unsigned(address(26 downto 2))), be, di);
               queued := false;
               done3 <= '1';
               more := true;
               row := (others => 'X'); -- (its own row is not remembered)
               wait_for := 6;
            elsif req = '1' or queued then
               queued := false;
               base := to_integer(unsigned(address(26 downto 2)));
               odd <= address(0) = '1';
               for_cache := iscache = '1';
               for_dma := dma = '1';
               cache_addr <= address(11 downto 4);
               taken3 <= dma;
               count <= to_integer(unsigned(dmacnt));
               reading := true;
               age := 0;
               wait_for := 12;
            end if;
         end if;
      end if;
   end process;
end architecture;

-- The DDR3 the core keeps its video memory in: 64 bits a clock, each read after sixteen
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity ddr is
   port (
      clk, rd, we : in std_logic;
      burst : in std_logic_vector(7 downto 0);
      address : in std_logic_vector(28 downto 0);
      din : in std_logic_vector(63 downto 0);
      be : in std_logic_vector(7 downto 0);
      dout : out std_logic_vector(63 downto 0) := (others => '0');
      ready : out std_logic := '0');
end entity;

architecture sim of ddr is
begin
   process
      type store is array (natural range <>) of integer;
      variable data : store(0 to 2**24 - 1) := (others => 0);
      variable at, n : natural;
      variable v : std_logic_vector(63 downto 0);
   begin
      wait until rising_edge(clk);
      at := to_integer(unsigned(address(22 downto 0))) * 2;
      if rd = '1' then
         n := to_integer(unsigned(burst));
         for i in 1 to 16 loop
            wait until rising_edge(clk);
         end loop;
         for i in 0 to n - 1 loop
            dout <= std_logic_vector(to_signed(data((at + i * 2 + 1) mod 2**24), 32)) & std_logic_vector(to_signed(data((at + i * 2) mod 2**24), 32));
            ready <= '1';
            wait until rising_edge(clk);
         end loop;
         ready <= '0';
      elsif we = '1' then
         v := std_logic_vector(to_signed(data(at + 1), 32)) & std_logic_vector(to_signed(data(at), 32));
         for i in 0 to 7 loop
            if be(i) = '1' then
               v(i * 8 + 7 downto i * 8) := din(i * 8 + 7 downto i * 8);
            end if;
         end loop;
         data(at) := to_integer(signed(v(31 downto 0)));
         data(at + 1) := to_integer(signed(v(63 downto 32)));
      end if;
   end process;
end architecture;
