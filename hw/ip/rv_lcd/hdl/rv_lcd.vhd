--------------------------------------------------------------------------------
-- rv_lcd.vhd  (top del IP "RoboVolt LCD")
-- Une el esclavo AXI4-Lite genérico con el núcleo de la pantalla.
-- Espacio de direcciones: 64 KB (registros abajo, framebuffer en 0x8000).
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity rv_lcd is
    port (
        s_axi_aclk    : in  std_logic;
        s_axi_aresetn : in  std_logic;
        s_axi_awaddr  : in  std_logic_vector(15 downto 0);
        s_axi_awprot  : in  std_logic_vector(2 downto 0);
        s_axi_awvalid : in  std_logic;
        s_axi_awready : out std_logic;
        s_axi_wdata   : in  std_logic_vector(31 downto 0);
        s_axi_wstrb   : in  std_logic_vector(3 downto 0);
        s_axi_wvalid  : in  std_logic;
        s_axi_wready  : out std_logic;
        s_axi_bresp   : out std_logic_vector(1 downto 0);
        s_axi_bvalid  : out std_logic;
        s_axi_bready  : in  std_logic;
        s_axi_araddr  : in  std_logic_vector(15 downto 0);
        s_axi_arprot  : in  std_logic_vector(2 downto 0);
        s_axi_arvalid : in  std_logic;
        s_axi_arready : out std_logic;
        s_axi_rdata   : out std_logic_vector(31 downto 0);
        s_axi_rresp   : out std_logic_vector(1 downto 0);
        s_axi_rvalid  : out std_logic;
        s_axi_rready  : in  std_logic;

        irq           : out std_logic;

        lcd_sck       : out std_logic;
        lcd_mosi      : out std_logic;
        lcd_cs_n      : out std_logic;
        lcd_dc        : out std_logic;
        lcd_rst_n     : out std_logic
    );

end entity;

architecture rtl of rv_lcd is
    attribute X_INTERFACE_INFO : string;
    attribute X_INTERFACE_PARAMETER : string;
    attribute X_INTERFACE_INFO of s_axi_aclk : signal is "xilinx.com:signal:clock:1.0 s_axi_aclk CLK";
    attribute X_INTERFACE_PARAMETER of s_axi_aclk : signal is "ASSOCIATED_BUSIF s_axi, ASSOCIATED_RESET s_axi_aresetn";
    attribute X_INTERFACE_INFO of s_axi_aresetn : signal is "xilinx.com:signal:reset:1.0 s_axi_aresetn RST";
    attribute X_INTERFACE_PARAMETER of s_axi_aresetn : signal is "POLARITY ACTIVE_LOW";
    attribute X_INTERFACE_INFO of irq : signal is "xilinx.com:signal:interrupt:1.0 irq INTERRUPT";
    attribute X_INTERFACE_PARAMETER of irq : signal is "SENSITIVITY LEVEL_HIGH";

    signal wr_en, rd_en     : std_logic;
    signal wr_addr, rd_addr : unsigned(13 downto 0);
    signal wr_data, rd_data : std_logic_vector(31 downto 0);
    signal wr_strb          : std_logic_vector(3 downto 0);
begin
    u_axi : entity work.rv_axil_slave
        generic map (ADDR_W => 16)
        port map (
            aclk => s_axi_aclk, aresetn => s_axi_aresetn,
            s_axi_awaddr => s_axi_awaddr, s_axi_awvalid => s_axi_awvalid,
            s_axi_awready => s_axi_awready, s_axi_wdata => s_axi_wdata,
            s_axi_wstrb => s_axi_wstrb, s_axi_wvalid => s_axi_wvalid,
            s_axi_wready => s_axi_wready, s_axi_bresp => s_axi_bresp,
            s_axi_bvalid => s_axi_bvalid, s_axi_bready => s_axi_bready,
            s_axi_araddr => s_axi_araddr, s_axi_arvalid => s_axi_arvalid,
            s_axi_arready => s_axi_arready, s_axi_rdata => s_axi_rdata,
            s_axi_rresp => s_axi_rresp, s_axi_rvalid => s_axi_rvalid,
            s_axi_rready => s_axi_rready,
            wr_en => wr_en, wr_addr => wr_addr, wr_data => wr_data, wr_strb => wr_strb,
            rd_en => rd_en, rd_addr => rd_addr, rd_data => rd_data);

    u_core : entity work.rv_lcd_core
        port map (
            clk => s_axi_aclk, rstn => s_axi_aresetn,
            wr_en => wr_en, wr_addr => wr_addr, wr_data => wr_data, wr_strb => wr_strb,
            rd_en => rd_en, rd_addr => rd_addr, rd_data => rd_data,
            irq => irq,
            lcd_sck => lcd_sck, lcd_mosi => lcd_mosi, lcd_cs_n => lcd_cs_n,
            lcd_dc => lcd_dc, lcd_rst_n => lcd_rst_n);
end architecture;
