--------------------------------------------------------------------------------
-- rv_rgb_core.vhd
-- PWM de 8 bits para el LED RGB de la booster (cada color se maneja con un
-- transistor NPN: '1' enciende). Frecuencia: 100 MHz / 16 / 256 = 24.4 kHz,
-- sin parpadeo visible.
--
-- Mapa de registros:
--   0x00 COLOR RW [23:16] rojo, [15:8] verde, [7:0] azul
--   0x04 ID    R  0x52564C44 ("RVLD")
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity rv_rgb_core is
    port (
        clk     : in  std_logic;
        rstn    : in  std_logic;
        wr_en   : in  std_logic;
        wr_addr : in  unsigned(1 downto 0);
        wr_data : in  std_logic_vector(31 downto 0);
        rd_en   : in  std_logic;
        rd_addr : in  unsigned(1 downto 0);
        rd_data : out std_logic_vector(31 downto 0);
        led_r   : out std_logic;
        led_g   : out std_logic;
        led_b   : out std_logic
    );
end entity;

architecture rtl of rv_rgb_core is
    signal color : std_logic_vector(23 downto 0) := (others => '0');
    signal pre   : unsigned(3 downto 0) := (others => '0');
    signal cnt   : unsigned(7 downto 0) := (others => '0');
begin
    process(clk)
    begin
        if rising_edge(clk) then
            if rstn = '0' then
                color   <= (others => '0');
                pre     <= (others => '0');
                cnt     <= (others => '0');
                led_r   <= '0';
                led_g   <= '0';
                led_b   <= '0';
                rd_data <= (others => '0');
            else
                if wr_en = '1' and wr_addr = 0 then
                    color <= wr_data(23 downto 0);
                end if;

                if rd_en = '1' then
                    rd_data <= (others => '0');
                    if rd_addr = 0 then
                        rd_data(23 downto 0) <= color;
                    elsif rd_addr = 1 then
                        rd_data <= x"52564C44";
                    end if;
                end if;

                pre <= pre + 1;
                if pre = 15 then
                    cnt <= cnt + 1;
                end if;

                if cnt < unsigned(color(23 downto 16)) then led_r <= '1'; else led_r <= '0'; end if;
                if cnt < unsigned(color(15 downto 8))  then led_g <= '1'; else led_g <= '0'; end if;
                if cnt < unsigned(color(7 downto 0))   then led_b <= '1'; else led_b <= '0'; end if;
            end if;
        end if;
    end process;
end architecture;
