--------------------------------------------------------------------------------
-- rv_audio_core.vhd
-- "Chip de sonido" estilo NES para el buzzer de la booster (CEM-1203).
--
--   * 3 voces tonales (0..2): oscilador de fase de 32 bits (DDS). La CPU
--     escribe directamente el incremento de fase:
--         FREQ = f_Hz * 2^32 / 100 MHz   (~42.95 * f)
--     así el hardware no necesita divisores (el divisor combinacional del
--     IP de 2024 rompía el timing por -72 ns).
--     Forma de onda: pulso con ciclo de trabajo de 8 bits, triángulo o sierra.
--   * 1 voz de ruido (3): LFSR de 15 bits como el APU de la NES, con modo
--     "corto" (tono metálico). FREQ fija cada cuánto avanza el LFSR.
--   * Mezclador: suma de las 4 voces * volumen maestro, saturada a 8 bits.
--   * Salida: PWM de 8 bits a 100 MHz / 256 = 390.6 kHz. El transistor y la
--     bobina del buzzer filtran la portadora y se escucha la mezcla.
--   * Modo DIRECTO: la salida es el OR de los pulsos activos, a amplitud
--     completa, como el buzzer original (más fuerte, pero sin mezcla).
--
-- Mapa de registros (offset en bytes):
--   0x00 CTRL    RW [0] ENABLE (def. 1), [1] DIRECT, [15:8] MASTER (def. 255)
--   0x04 STATUS  R  [0] MUTE (entrada desde VIO), [15:8] nivel de mezcla actual
--   0x08 ID      R  0x52564155 ("RVAU")
--   0x10+0x10*n  RW FREQ[n]   incremento de fase (32 bits)
--   0x14+0x10*n  RW VOL[n]    [7:0] volumen
--   0x18+0x10*n  RW SHAPE[n]  voces 0-2: [7:0] DUTY, [9:8] ONDA (0 pulso,
--                             1 triángulo, 2 sierra). Voz 3: [0] modo corto.
--   0x1C+0x10*n  W  RESET[n]  reinicia la fase (ataque limpio de una nota)
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity rv_audio_core is
    port (
        clk     : in  std_logic;
        rstn    : in  std_logic;
        wr_en   : in  std_logic;
        wr_addr : in  unsigned(4 downto 0);
        wr_data : in  std_logic_vector(31 downto 0);
        rd_en   : in  std_logic;
        rd_addr : in  unsigned(4 downto 0);
        rd_data : out std_logic_vector(31 downto 0);
        mute    : in  std_logic;
        buzzer  : out std_logic;
        level   : out std_logic_vector(7 downto 0)   -- para ILA
    );
end entity;

architecture rtl of rv_audio_core is
    constant ID_VALUE : std_logic_vector(31 downto 0) := x"52564155";

    type u32_arr is array (0 to 3) of unsigned(31 downto 0);
    type u8_arr  is array (0 to 3) of unsigned(7 downto 0);
    type u2_arr  is array (0 to 3) of unsigned(1 downto 0);

    signal freq  : u32_arr := (others => (others => '0'));
    signal phase : u32_arr := (others => (others => '0'));
    signal vol   : u8_arr  := (others => (others => '0'));
    signal duty  : u8_arr  := (others => to_unsigned(128, 8));
    signal wave  : u2_arr  := (others => (others => '0'));
    signal noise_short : std_logic := '0';
    signal lfsr  : std_logic_vector(14 downto 0) := (0 => '1', others => '0');

    signal enable : std_logic := '1';
    signal direct : std_logic := '0';
    signal master : unsigned(7 downto 0) := (others => '1');

    -- etapas del pipeline de mezcla
    signal amp   : u8_arr := (others => (others => '0'));    -- forma de onda 0..255
    signal vout  : u8_arr := (others => (others => '0'));    -- amp * vol
    signal pulse_bits : std_logic_vector(2 downto 0) := (others => '0');
    signal mix_sum : unsigned(9 downto 0) := (others => '0');
    signal mix_lvl : unsigned(7 downto 0) := (others => '0');

    signal pwm_cnt : unsigned(7 downto 0) := (others => '0');
    signal pwm_lvl : unsigned(7 downto 0) := (others => '0');
    signal out_r   : std_logic := '0';
    signal mute_s  : std_logic_vector(1 downto 0) := (others => '0');
begin
    buzzer <= out_r;
    level  <= std_logic_vector(mix_lvl);

    ----------------------------------------------------------------------------
    -- registros
    ----------------------------------------------------------------------------
    p_regs : process(clk)
        variable v : integer range 0 to 3;
    begin
        if rising_edge(clk) then
            if rstn = '0' then
                enable <= '1';
                direct <= '0';
                master <= (others => '1');
                freq   <= (others => (others => '0'));
                vol    <= (others => (others => '0'));
                duty   <= (others => to_unsigned(128, 8));
                wave   <= (others => (others => '0'));
                noise_short <= '0';
                rd_data <= (others => '0');
            else
                if wr_en = '1' then
                    if wr_addr(4 downto 2) = "000" then
                        if wr_addr(1 downto 0) = "00" then
                            enable <= wr_data(0);
                            direct <= wr_data(1);
                            master <= unsigned(wr_data(15 downto 8));
                        end if;
                    elsif wr_addr(4 downto 2) <= 4 then
                        v := to_integer(wr_addr(4 downto 2)) - 1;      -- voz 0..3
                        case wr_addr(1 downto 0) is
                            when "00" => freq(v) <= unsigned(wr_data);
                            when "01" => vol(v)  <= unsigned(wr_data(7 downto 0));
                            when "10" =>
                                duty(v) <= unsigned(wr_data(7 downto 0));
                                wave(v) <= unsigned(wr_data(9 downto 8));
                                if v = 3 then
                                    noise_short <= wr_data(0);
                                end if;
                            when others => null;                      -- RESET: ver p_osc
                        end case;
                    end if;
                end if;

                if rd_en = '1' then
                    rd_data <= (others => '0');
                    if rd_addr(4 downto 2) = "000" then
                        case rd_addr(1 downto 0) is
                            when "00" =>
                                rd_data(0) <= enable;
                                rd_data(1) <= direct;
                                rd_data(15 downto 8) <= std_logic_vector(master);
                            when "01" =>
                                rd_data(0) <= mute_s(1);
                                rd_data(15 downto 8) <= std_logic_vector(mix_lvl);
                            when "10" => rd_data <= ID_VALUE;
                            when others => null;
                        end case;
                    elsif rd_addr(4 downto 2) <= 4 then
                        v := to_integer(rd_addr(4 downto 2)) - 1;
                        case rd_addr(1 downto 0) is
                            when "00" => rd_data <= std_logic_vector(freq(v));
                            when "01" => rd_data(7 downto 0) <= std_logic_vector(vol(v));
                            when "10" =>
                                rd_data(7 downto 0) <= std_logic_vector(duty(v));
                                rd_data(9 downto 8) <= std_logic_vector(wave(v));
                            when others => null;
                        end case;
                    end if;
                end if;
            end if;
        end if;
    end process;

    ----------------------------------------------------------------------------
    -- osciladores + ruido + mezcla (pipeline de 3 etapas a 100 MHz)
    ----------------------------------------------------------------------------
    p_osc : process(clk)
        variable sum   : unsigned(31 downto 0);
        variable carry : std_logic;
        variable fb    : std_logic;
        variable tri   : unsigned(7 downto 0);
        variable scaled: unsigned(17 downto 0);
        variable acc   : unsigned(9 downto 0);
    begin
        if rising_edge(clk) then
            if rstn = '0' then
                phase <= (others => (others => '0'));
                lfsr  <= (0 => '1', others => '0');
                amp   <= (others => (others => '0'));
                vout  <= (others => (others => '0'));
                pulse_bits <= (others => '0');
                mix_sum <= (others => '0');
                mix_lvl <= (others => '0');
            else
                -- etapa 1: fase y forma de onda --------------------------------
                for i in 0 to 2 loop
                    if wr_en = '1' and wr_addr = to_unsigned(4*(i+1) + 3, 5) then
                        phase(i) <= (others => '0');                 -- RESET[i]
                    else
                        phase(i) <= phase(i) + freq(i);
                    end if;

                    case wave(i) is
                        when "01" =>                                 -- triángulo
                            if phase(i)(31) = '0' then
                                tri := phase(i)(30 downto 23);
                            else
                                tri := not phase(i)(30 downto 23);
                            end if;
                            amp(i) <= tri;
                        when "10" =>                                 -- sierra
                            amp(i) <= phase(i)(31 downto 24);
                        when others =>                               -- pulso
                            if phase(i)(31 downto 24) < duty(i) then
                                amp(i) <= (others => '1');
                            else
                                amp(i) <= (others => '0');
                            end if;
                    end case;

                    if wave(i) = "00" and phase(i)(31 downto 24) < duty(i) and vol(i) /= 0 then
                        pulse_bits(i) <= '1';
                    else
                        pulse_bits(i) <= '0';
                    end if;
                end loop;

                -- ruido: el acarreo del acumulador marca el paso del LFSR
                sum   := phase(3) + freq(3);
                carry := '0';
                if sum < phase(3) then
                    carry := '1';
                end if;
                phase(3) <= sum;
                if carry = '1' then
                    if noise_short = '1' then
                        fb := lfsr(0) xor lfsr(6);
                    else
                        fb := lfsr(0) xor lfsr(1);
                    end if;
                    lfsr <= fb & lfsr(14 downto 1);
                end if;
                if lfsr(0) = '0' then
                    amp(3) <= (others => '1');
                else
                    amp(3) <= (others => '0');
                end if;

                -- etapa 2: volumen por voz (8x8 bits) --------------------------
                for i in 0 to 3 loop
                    vout(i) <= resize(shift_right(amp(i) * vol(i) + amp(i) + vol(i), 8), 8);
                end loop;

                -- etapa 3: suma, volumen maestro y saturación ------------------
                acc := resize(vout(0), 10) + resize(vout(1), 10) +
                       resize(vout(2), 10) + resize(vout(3), 10);
                mix_sum <= acc;
                scaled  := mix_sum * master;
                if scaled(17 downto 8) > 255 then
                    mix_lvl <= (others => '1');
                else
                    mix_lvl <= scaled(15 downto 8);
                end if;
            end if;
        end if;
    end process;

    ----------------------------------------------------------------------------
    -- salida PWM de 8 bits (el nivel se toma al inicio de cada periodo)
    ----------------------------------------------------------------------------
    p_pwm : process(clk)
    begin
        if rising_edge(clk) then
            mute_s <= mute_s(0) & mute;
            if rstn = '0' then
                pwm_cnt <= (others => '0');
                pwm_lvl <= (others => '0');
                out_r   <= '0';
            else
                pwm_cnt <= pwm_cnt + 1;
                if pwm_cnt = 255 then
                    pwm_lvl <= mix_lvl;
                end if;

                if enable = '0' or mute_s(1) = '1' or master = 0 then
                    out_r <= '0';
                elsif direct = '1' then
                    out_r <= pulse_bits(0) or pulse_bits(1) or pulse_bits(2);
                elsif pwm_cnt < pwm_lvl then
                    out_r <= '1';
                else
                    out_r <= '0';
                end if;
            end if;
        end if;
    end process;
end architecture;
