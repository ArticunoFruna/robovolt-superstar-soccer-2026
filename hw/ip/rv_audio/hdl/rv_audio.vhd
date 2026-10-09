--------------------------------------------------------------------------------
-- rv_audio.vhd  (top del IP "RoboVolt Audio")
-- Une el esclavo AXI4-Lite genérico con el núcleo rv_audio_core.
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity rv_audio is
    port (
        s_axi_aclk    : in  std_logic;
        s_axi_aresetn : in  std_logic;
        s_axi_awaddr  : in  std_logic_vector(6 downto 0);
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
        s_axi_araddr  : in  std_logic_vector(6 downto 0);
        s_axi_arprot  : in  std_logic_vector(2 downto 0);
        s_axi_arvalid : in  std_logic;
        s_axi_arready : out std_logic;
        s_axi_rdata   : out std_logic_vector(31 downto 0);
        s_axi_rresp   : out std_logic_vector(1 downto 0);
        s_axi_rvalid  : out std_logic;
        s_axi_rready  : in  std_logic;
        mute          : in  std_logic;
        buzzer        : out std_logic;
        level         : out std_logic_vector(7 downto 0)
    );

end entity;

architecture rtl of rv_audio is
    attribute X_INTERFACE_INFO : string;
    attribute X_INTERFACE_PARAMETER : string;
    attribute X_INTERFACE_INFO of s_axi_aclk : signal is "xilinx.com:signal:clock:1.0 s_axi_aclk CLK";
    attribute X_INTERFACE_PARAMETER of s_axi_aclk : signal is "ASSOCIATED_BUSIF s_axi, ASSOCIATED_RESET s_axi_aresetn";
    attribute X_INTERFACE_INFO of s_axi_aresetn : signal is "xilinx.com:signal:reset:1.0 s_axi_aresetn RST";
    attribute X_INTERFACE_PARAMETER of s_axi_aresetn : signal is "POLARITY ACTIVE_LOW";

    signal wr_en, rd_en     : std_logic;
    signal wr_addr, rd_addr : unsigned(4 downto 0);
    signal wr_data, rd_data : std_logic_vector(31 downto 0);
    signal wr_strb          : std_logic_vector(3 downto 0);
begin
    u_axi : entity work.rv_axil_slave
        generic map (ADDR_W => 7)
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

    u_core : entity work.rv_audio_core
        port map (
            clk => s_axi_aclk, rstn => s_axi_aresetn,
            wr_en => wr_en, wr_addr => wr_addr, wr_data => wr_data,
            rd_en => rd_en, rd_addr => rd_addr, rd_data => rd_data,
            mute => mute, buzzer => buzzer, level => level);
end architecture;
