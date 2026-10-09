--------------------------------------------------------------------------------
-- rv_adc_core.vhd
-- Escáner automático del ADC ROHM BH2715FV (10 bits, 8 canales, SPI) de la
-- tarjeta adaptadora. Lee los 8 canales en ronda, sin intervención de la CPU,
-- y deja los resultados en registros.
--
-- Protocolo (hoja de datos BH2715FV):
--   * CSB en bajo inicia la conversión; cada trama son 16 flancos de SCLK.
--   * SDIN se captura en los flancos de subida: el byte de control lleva el
--     canal en los bits [5:3] y vale para la conversión SIGUIENTE.
--   * SDOUT cambia en los flancos de bajada: 4 ceros, D9..D0 y 2 ceros.
--   * SCLK permitido: 0.8 a 3.52 MHz  ->  por defecto 100 MHz / 32 = 3.125 MHz
--     (el diseño de 2024 lo usaba a 50 MHz, fuera de especificación).
--
-- Canales: 0 joy X, 1 joy Y, 2 acc X, 3 acc Y, 4 acc Z, 5 micrófono,
--          6 potenciómetro 1, 7 potenciómetro 2.
--
-- Mapa de registros (offset en bytes):
--   0x00 CTRL     RW [0] ENABLE (def. 1), [15:8] SCLK_HALF (def. 16),
--                    [23:16] CS_GAP: ciclos con CSB en alto entre tramas (def. 32)
--   0x04 COUNT    R  número de tramas leídas (para medir la tasa de muestreo)
--   0x08 MIC_P2P  R  [9:0] pico a pico del micrófono en la última ventana
--                    [31:16] número de ventanas completadas
--   0x0C ID       R  0x52564144 ("RVAD")
--   0x20 + 4*n    R  RAW[n]  último valor del canal n (10 bits)
--   0x40 + 4*n    R  FILT[n] valor filtrado (IIR, alfa = 1/8)
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity rv_adc_core is
    generic (
        MIC_CH      : integer := 5;
        MIC_WINDOW  : integer := 512      -- muestras del micrófono por ventana
    );
    port (
        clk       : in  std_logic;
        rstn      : in  std_logic;
        wr_en     : in  std_logic;
        wr_addr   : in  unsigned(4 downto 0);
        wr_data   : in  std_logic_vector(31 downto 0);
        rd_en     : in  std_logic;
        rd_addr   : in  unsigned(4 downto 0);
        rd_data   : out std_logic_vector(31 downto 0);
        -- nivel del micrófono para depurar con ILA/VIO
        mic_level : out std_logic_vector(9 downto 0);
        -- pines del ADC
        adc_sclk  : out std_logic;
        adc_cs_n  : out std_logic;
        adc_sdin  : out std_logic;      -- hacia el ADC (MOSI)
        adc_sdout : in  std_logic       -- desde el ADC (MISO)
    );
end entity;

architecture rtl of rv_adc_core is
    constant ID_VALUE : std_logic_vector(31 downto 0) := x"52564144";

    type raw_arr_t  is array (0 to 7) of unsigned(9 downto 0);
    type filt_arr_t is array (0 to 7) of unsigned(12 downto 0);  -- 10.3 punto fijo
    signal raw  : raw_arr_t  := (others => (others => '0'));
    signal filt : filt_arr_t := (others => (others => '0'));

    signal enable    : std_logic := '1';
    signal sclk_half : unsigned(7 downto 0) := to_unsigned(16, 8);
    signal cs_gap    : unsigned(7 downto 0) := to_unsigned(32, 8);
    signal count     : unsigned(31 downto 0) := (others => '0');

    type st_t is (S_GAP, S_SETUP, S_LOW, S_HIGH);
    signal st      : st_t := S_GAP;
    signal cnt     : unsigned(7 downto 0) := (others => '0');
    signal bitn    : unsigned(3 downto 0) := (others => '0');  -- 15..0
    signal tx      : std_logic_vector(15 downto 0) := (others => '0');
    signal rx      : std_logic_vector(15 downto 0) := (others => '0');
    signal conv_ch : unsigned(2 downto 0) := (others => '0'); -- canal que se convierte ahora
    signal next_ch : unsigned(2 downto 0) := (others => '0'); -- canal que se pide en esta trama
    signal valid   : std_logic := '0';                         -- descarta la primera trama
    signal sdout_s : std_logic_vector(1 downto 0) := (others => '0');

    -- envolvente del micrófono
    signal mic_min, mic_max : unsigned(9 downto 0) := (others => '0');
    signal mic_p2p          : unsigned(9 downto 0) := (others => '0');
    signal mic_n            : unsigned(15 downto 0) := (others => '0');
    signal mic_windows      : unsigned(15 downto 0) := (others => '0');

    signal sclk_r, cs_r, sdin_r : std_logic := '0';
begin
    adc_sclk  <= sclk_r;
    adc_cs_n  <= cs_r;
    adc_sdin  <= sdin_r;
    mic_level <= std_logic_vector(mic_p2p);

    p_main : process(clk)
        variable sample : unsigned(9 downto 0);
        variable ch     : integer range 0 to 7;
    begin
        if rising_edge(clk) then
            -- sincronizador de la entrada asíncrona
            sdout_s <= sdout_s(0) & adc_sdout;

            if rstn = '0' then
                enable    <= '1';
                sclk_half <= to_unsigned(16, 8);
                cs_gap    <= to_unsigned(32, 8);
                count     <= (others => '0');
                st        <= S_GAP;
                cnt       <= (others => '0');
                sclk_r    <= '0';
                cs_r      <= '1';
                sdin_r    <= '0';
                conv_ch   <= (others => '0');
                next_ch   <= (others => '0');
                valid     <= '0';
                mic_min   <= (others => '1');
                mic_max   <= (others => '0');
                mic_p2p   <= (others => '0');
                mic_n     <= (others => '0');
                mic_windows <= (others => '0');
                rd_data   <= (others => '0');
            else
                ------------------------------------------------------------------
                -- registros
                ------------------------------------------------------------------
                if wr_en = '1' and wr_addr = 0 then
                    enable <= wr_data(0);
                    if unsigned(wr_data(15 downto 8)) /= 0 then
                        sclk_half <= unsigned(wr_data(15 downto 8));
                    end if;
                    if unsigned(wr_data(23 downto 16)) /= 0 then
                        cs_gap <= unsigned(wr_data(23 downto 16));
                    end if;
                end if;

                if rd_en = '1' then
                    rd_data <= (others => '0');
                    if rd_addr(4 downto 3) = "01" then           -- 0x20..0x3C
                        rd_data(9 downto 0) <= std_logic_vector(raw(to_integer(rd_addr(2 downto 0))));
                    elsif rd_addr(4 downto 3) = "10" then        -- 0x40..0x5C
                        rd_data(9 downto 0) <= std_logic_vector(filt(to_integer(rd_addr(2 downto 0)))(12 downto 3));
                    else
                        case to_integer(rd_addr) is
                            when 0 =>
                                rd_data(0) <= enable;
                                rd_data(15 downto 8)  <= std_logic_vector(sclk_half);
                                rd_data(23 downto 16) <= std_logic_vector(cs_gap);
                            when 1 => rd_data <= std_logic_vector(count);
                            when 2 =>
                                rd_data(9 downto 0)   <= std_logic_vector(mic_p2p);
                                rd_data(31 downto 16) <= std_logic_vector(mic_windows);
                            when 3 => rd_data <= ID_VALUE;
                            when others => null;
                        end case;
                    end if;
                end if;

                ------------------------------------------------------------------
                -- máquina de estados SPI (modo 0)
                ------------------------------------------------------------------
                case st is
                    when S_GAP =>          -- CSB en alto entre tramas
                        cs_r   <= '1';
                        sclk_r <= '0';
                        if cnt >= cs_gap and enable = '1' then
                            cnt  <= (others => '0');
                            cs_r <= '0';
                            -- byte de control: canal pedido en [5:3], resto en 0
                            tx   <= "00" & std_logic_vector(next_ch) & "000" & x"00";
                            st   <= S_SETUP;
                        else
                            cnt <= cnt + 1;
                        end if;

                    when S_SETUP =>        -- tCS: medio periodo antes del primer flanco
                        sdin_r <= tx(15);
                        if cnt >= sclk_half - 1 then
                            cnt  <= (others => '0');
                            bitn <= to_unsigned(15, 4);
                            st   <= S_LOW;
                        else
                            cnt <= cnt + 1;
                        end if;

                    when S_LOW =>          -- fin del semiperiodo bajo -> flanco de subida
                        if cnt >= sclk_half - 1 then
                            cnt    <= (others => '0');
                            sclk_r <= '1';
                            -- se muestrea SDOUT en el flanco de subida
                            rx     <= rx(14 downto 0) & sdout_s(1);
                            st     <= S_HIGH;
                        else
                            cnt <= cnt + 1;
                        end if;

                    when S_HIGH =>         -- fin del semiperiodo alto -> flanco de bajada
                        if cnt >= sclk_half - 1 then
                            cnt    <= (others => '0');
                            sclk_r <= '0';
                            if bitn = 0 then
                                st <= S_GAP;
                                count <= count + 1;
                                -- resultado de la trama: canal pedido en la trama anterior
                                if valid = '1' then
                                    sample := unsigned(rx(11 downto 2));
                                    ch     := to_integer(conv_ch);
                                    raw(ch)  <= sample;
                                    -- IIR: f = f + (x - f)/8, en punto fijo 10.3
                                    filt(ch) <= filt(ch) - shift_right(filt(ch), 3) + resize(sample, 13);
                                    if ch = MIC_CH then
                                        if mic_n = MIC_WINDOW - 1 then
                                            -- fin de ventana: se publica max-min y se reinicia
                                            if sample > mic_max then
                                                mic_p2p <= sample - mic_min;
                                            elsif sample < mic_min then
                                                mic_p2p <= mic_max - sample;
                                            else
                                                mic_p2p <= mic_max - mic_min;
                                            end if;
                                            mic_min <= (others => '1');
                                            mic_max <= (others => '0');
                                            mic_n   <= (others => '0');
                                            mic_windows <= mic_windows + 1;
                                        else
                                            if sample < mic_min then mic_min <= sample; end if;
                                            if sample > mic_max then mic_max <= sample; end if;
                                            mic_n <= mic_n + 1;
                                        end if;
                                    end if;
                                end if;
                                valid   <= '1';
                                conv_ch <= next_ch;
                                next_ch <= next_ch + 1;
                            else
                                bitn   <= bitn - 1;
                                -- el ADC captura SDIN en el flanco de subida: se cambia en bajada
                                sdin_r <= tx(to_integer(bitn) - 1);
                                st     <= S_LOW;
                            end if;
                        else
                            cnt <= cnt + 1;
                        end if;
                end case;
            end if;
        end if;
    end process;
end architecture;
