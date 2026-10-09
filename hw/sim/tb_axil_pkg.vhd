--------------------------------------------------------------------------------
-- tb_axil_pkg.vhd
-- Procedimientos de testbench para hacer escrituras/lecturas AXI4-Lite,
-- equivalentes a Xil_Out32 / Xil_In32 desde la CPU.
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package tb_axil_pkg is
    type axil_m2s_t is record
        awaddr  : std_logic_vector(15 downto 0);
        awvalid : std_logic;
        wdata   : std_logic_vector(31 downto 0);
        wstrb   : std_logic_vector(3 downto 0);
        wvalid  : std_logic;
        bready  : std_logic;
        araddr  : std_logic_vector(15 downto 0);
        arvalid : std_logic;
        rready  : std_logic;
    end record;

    type axil_s2m_t is record
        awready : std_logic;
        wready  : std_logic;
        bvalid  : std_logic;
        arready : std_logic;
        rdata   : std_logic_vector(31 downto 0);
        rvalid  : std_logic;
    end record;

    constant AXIL_IDLE : axil_m2s_t := (
        awaddr => (others => '0'), awvalid => '0', wdata => (others => '0'),
        wstrb => "1111", wvalid => '0', bready => '0',
        araddr => (others => '0'), arvalid => '0', rready => '0');

    procedure axil_write(signal clk : in std_logic;
                         signal m   : inout axil_m2s_t;
                         signal s   : in axil_s2m_t;
                         addr : in natural; data : in std_logic_vector(31 downto 0));

    procedure axil_read(signal clk : in std_logic;
                        signal m   : inout axil_m2s_t;
                        signal s   : in axil_s2m_t;
                        addr : in natural; data : out std_logic_vector(31 downto 0));
end package;

package body tb_axil_pkg is
    procedure axil_write(signal clk : in std_logic;
                         signal m   : inout axil_m2s_t;
                         signal s   : in axil_s2m_t;
                         addr : in natural; data : in std_logic_vector(31 downto 0)) is
        variable aw_done, w_done : boolean := false;
    begin
        wait until rising_edge(clk);
        m.awaddr  <= std_logic_vector(to_unsigned(addr, 16));
        m.awvalid <= '1';
        m.wdata   <= data;
        m.wstrb   <= "1111";
        m.wvalid  <= '1';
        m.bready  <= '1';
        loop
            wait until rising_edge(clk);
            if s.awready = '1' then aw_done := true; m.awvalid <= '0'; end if;
            if s.wready  = '1' then w_done  := true; m.wvalid  <= '0'; end if;
            exit when aw_done and w_done;
        end loop;
        loop
            if s.bvalid = '1' then
                wait until rising_edge(clk);
                exit;
            end if;
            wait until rising_edge(clk);
        end loop;
        m.bready <= '0';
    end procedure;

    procedure axil_read(signal clk : in std_logic;
                        signal m   : inout axil_m2s_t;
                        signal s   : in axil_s2m_t;
                        addr : in natural; data : out std_logic_vector(31 downto 0)) is
    begin
        wait until rising_edge(clk);
        m.araddr  <= std_logic_vector(to_unsigned(addr, 16));
        m.arvalid <= '1';
        m.rready  <= '1';
        loop
            wait until rising_edge(clk);
            if s.arready = '1' then m.arvalid <= '0'; end if;
            if s.rvalid = '1' then
                data := s.rdata;
                exit;
            end if;
        end loop;
        wait until rising_edge(clk);
        m.rready <= '0';
    end procedure;
end package body;
