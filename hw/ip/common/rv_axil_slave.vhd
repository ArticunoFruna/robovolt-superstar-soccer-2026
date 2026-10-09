--------------------------------------------------------------------------------
-- rv_axil_slave.vhd
-- Esclavo AXI4-Lite genérico que traduce el protocolo AXI a un "bus de
-- registros" simple. Así cada IP de RoboVolt solo implementa su lógica:
--
--   escritura: wr_en dura 1 ciclo junto con wr_addr / wr_data / wr_strb
--   lectura  : rd_en dura 1 ciclo junto con rd_addr; el IP debe entregar
--              rd_data REGISTRADO en el ciclo siguiente (latencia 1), lo que
--              permite leer tanto registros como BRAM.
--
-- Atiende una transacción a la vez (sin outstanding), suficiente para el
-- puerto GP0 del Zynq. Las direcciones se entregan alineadas a palabra
-- (los 2 bits bajos se descartan).
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity rv_axil_slave is
    generic (
        ADDR_W : integer := 8      -- ancho de dirección en bytes
    );
    port (
        aclk          : in  std_logic;
        aresetn       : in  std_logic;
        -- AXI4-Lite
        s_axi_awaddr  : in  std_logic_vector(ADDR_W-1 downto 0);
        s_axi_awvalid : in  std_logic;
        s_axi_awready : out std_logic;
        s_axi_wdata   : in  std_logic_vector(31 downto 0);
        s_axi_wstrb   : in  std_logic_vector(3 downto 0);
        s_axi_wvalid  : in  std_logic;
        s_axi_wready  : out std_logic;
        s_axi_bresp   : out std_logic_vector(1 downto 0);
        s_axi_bvalid  : out std_logic;
        s_axi_bready  : in  std_logic;
        s_axi_araddr  : in  std_logic_vector(ADDR_W-1 downto 0);
        s_axi_arvalid : in  std_logic;
        s_axi_arready : out std_logic;
        s_axi_rdata   : out std_logic_vector(31 downto 0);
        s_axi_rresp   : out std_logic_vector(1 downto 0);
        s_axi_rvalid  : out std_logic;
        s_axi_rready  : in  std_logic;
        -- Bus de registros hacia el IP
        wr_en         : out std_logic;
        wr_addr       : out unsigned(ADDR_W-3 downto 0);   -- índice de palabra
        wr_data       : out std_logic_vector(31 downto 0);
        wr_strb       : out std_logic_vector(3 downto 0);
        rd_en         : out std_logic;
        rd_addr       : out unsigned(ADDR_W-3 downto 0);
        rd_data       : in  std_logic_vector(31 downto 0)
    );
end entity;

architecture rtl of rv_axil_slave is
    signal awready_r, wready_r, bvalid_r : std_logic := '0';
    signal arready_r, rvalid_r           : std_logic := '0';
    signal rd_busy, rd_en_r, rd_wait     : std_logic := '0';
    signal rdata_r                       : std_logic_vector(31 downto 0) := (others => '0');
begin
    s_axi_awready <= awready_r;
    s_axi_wready  <= wready_r;
    s_axi_bvalid  <= bvalid_r;
    s_axi_bresp   <= "00";
    s_axi_arready <= arready_r;
    s_axi_rvalid  <= rvalid_r;
    s_axi_rdata   <= rdata_r;
    s_axi_rresp   <= "00";
    rd_en         <= rd_en_r;

    ----------------------------------------------------------------------------
    -- Canal de escritura: se espera dirección Y dato válidos, se aceptan ambos
    -- en el mismo ciclo y se responde OKAY.
    ----------------------------------------------------------------------------
    p_write : process(aclk)
    begin
        if rising_edge(aclk) then
            if aresetn = '0' then
                awready_r <= '0';
                wready_r  <= '0';
                bvalid_r  <= '0';
                wr_en     <= '0';
                wr_addr   <= (others => '0');
                wr_data   <= (others => '0');
                wr_strb   <= (others => '0');
            else
                awready_r <= '0';
                wready_r  <= '0';
                wr_en     <= '0';

                if bvalid_r = '1' and s_axi_bready = '1' then
                    bvalid_r <= '0';
                end if;

                -- bvalid_r='0' garantiza una sola transacción en curso
                if s_axi_awvalid = '1' and s_axi_wvalid = '1' and
                   awready_r = '0' and bvalid_r = '0' then
                    awready_r <= '1';
                    wready_r  <= '1';
                    bvalid_r  <= '1';
                    wr_en     <= '1';
                    wr_addr   <= unsigned(s_axi_awaddr(ADDR_W-1 downto 2));
                    wr_data   <= s_axi_wdata;
                    wr_strb   <= s_axi_wstrb;
                end if;
            end if;
        end if;
    end process;

    ----------------------------------------------------------------------------
    -- Canal de lectura: ciclo 0 acepta la dirección, ciclo 1 el IP ve rd_en,
    -- ciclo 2 llega rd_data registrado y se presenta rvalid.
    ----------------------------------------------------------------------------
    p_read : process(aclk)
    begin
        if rising_edge(aclk) then
            if aresetn = '0' then
                arready_r <= '0';
                rvalid_r  <= '0';
                rd_busy   <= '0';
                rd_en_r   <= '0';
                rd_wait   <= '0';
                rd_addr   <= (others => '0');
                rdata_r   <= (others => '0');
            else
                arready_r <= '0';
                rd_en_r   <= '0';
                rd_wait   <= rd_en_r;          -- rd_data válido un ciclo después

                if s_axi_arvalid = '1' and rd_busy = '0' then
                    arready_r <= '1';
                    rd_en_r   <= '1';
                    rd_busy   <= '1';
                    rd_addr   <= unsigned(s_axi_araddr(ADDR_W-1 downto 2));
                end if;

                if rd_wait = '1' then
                    rdata_r  <= rd_data;
                    rvalid_r <= '1';
                end if;

                if rvalid_r = '1' and s_axi_rready = '1' then
                    rvalid_r <= '0';
                    rd_busy  <= '0';
                end if;
            end if;
        end if;
    end process;
end architecture;
