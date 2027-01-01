   -- (put into the core's psx_top by build.sh) Every access the program makes to a register: clock, R or W, address, data
   process (clk1x)
      use std.textio.all;
      file f : text open write_mode is "bus.txt";
      variable n : natural := 0;
      variable d, dr : natural := 0;
      variable l : line;
      variable names : string(1 to 6);
      type pending is array (1 to 10) of boolean;
      variable was : pending := (others => false);
      variable at : pending;
      variable where : natural;
      procedure put(kind : string; address : natural; data : std_logic_vector) is
      begin
         write(l, n);
         write(l, " " & kind & " " & to_hstring(to_unsigned(address, 28)) & " " & to_hstring(data));
         writeline(f, l);
      end procedure;
      procedure port_log(k : natural; base : natural; address : unsigned; r, w : std_logic; din, dout : std_logic_vector) is
      begin
         if was(k) then -- (what was read comes a clock later)
            put("=", base, dout);
         end if;
         was(k) := r = '1';
         if r = '1' then
            put("R", base + to_integer(address), "0000");
         end if;
         if w = '1' then
            put("W", base + to_integer(address), din);
         end if;
      end procedure;
   begin
      if rising_edge(clk1x) then
         if reset_intern = '1' then
            n := 0;
         elsif ce = '1' then
            n := n + 1;
            port_log(1, 16#F801000#, bus_memc_addr, bus_memc_read, bus_memc_write, bus_memc_dataWrite, bus_memc_dataRead);
            port_log(2, 16#F801040#, bus_pad_addr, bus_pad_read, bus_pad_write, bus_pad_dataWrite, bus_pad_dataRead);
            port_log(3, 16#F801060#, bus_memc2_addr, bus_memc2_read, bus_memc2_write, bus_memc2_dataWrite, bus_memc2_dataRead);
            port_log(4, 16#F801070#, bus_irq_addr, bus_irq_read, bus_irq_write, bus_irq_dataWrite, bus_irq_dataRead);
            port_log(5, 16#F801080#, bus_dma_addr, bus_dma_read, bus_dma_write, bus_dma_dataWrite, bus_dma_dataRead);
            port_log(6, 16#F801100#, bus_tmr_addr, bus_tmr_read, bus_tmr_write, bus_tmr_dataWrite, bus_tmr_dataRead);
            port_log(7, 16#F801810#, bus_gpu_addr, bus_gpu_read, bus_gpu_write, bus_gpu_dataWrite, bus_gpu_dataRead);
            port_log(8, 16#F801C00#, bus_spu_addr, bus_spu_read, bus_spu_write, bus_spu_dataWrite, bus_spu_dataRead);
            port_log(9, 16#FA00000#, bus_znio_addr, bus_znio_read, bus_znio_write, bus_znio_dataWrite, bus_znio_dataRead);
         end if;
      end if;
   end process;
