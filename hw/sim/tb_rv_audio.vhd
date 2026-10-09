--------------------------------------------------------------------------------
-- tb_rv_audio.vhd
-- Verifica rv_audio:
--   1. Voz 0 en pulso 50 % a 1 kHz: el nivel de mezcla alterna con periodo 1 ms.
--   2. El PWM de salida tiene el ciclo de trabajo del nivel (filtro promedio).
--   3. Modo directo: la salida es la onda cuadrada de 1 kHz.
--   4. MUTE (entrada de VIO) apaga la salida.
--   5. La voz de ruido genera un nivel que cambia.
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.tb_axil_pkg.all;

entity tb_rv_audio is
end entity;

architecture sim of tb_rv_audio is
    signal clk  : std_logic := '0';
    signal rstn : std_logic := '0';
    signal m    : axil_m2s_t := AXIL_IDLE;
    signal s    : axil_s2m_t;
    signal bresp, rresp : std_logic_vector(1 downto 0);
    signal mute, buzzer : std_logic := '0';
    signal level : std_logic_vector(7 downto 0);
    signal done : boolean := false;

    function fw(f_hz : real) return std_logic_vector is
    begin
        -- incremento de fase = f * 2^32 / 100 MHz
        return std_logic_vector(to_unsigned(integer(f_hz * 42.94967296), 32));
    end function;
begin
    clk <= not clk after 5 ns when not done;

    dut : entity work.rv_audio
        port map (
            s_axi_aclk => clk, s_axi_aresetn => rstn,
            s_axi_awaddr => m.awaddr(6 downto 0), s_axi_awprot => "000", s_axi_awvalid => m.awvalid,
            s_axi_awready => s.awready, s_axi_wdata => m.wdata, s_axi_wstrb => m.wstrb,
            s_axi_wvalid => m.wvalid, s_axi_wready => s.wready, s_axi_bresp => bresp,
            s_axi_bvalid => s.bvalid, s_axi_bready => m.bready,
            s_axi_araddr => m.araddr(6 downto 0), s_axi_arprot => "000", s_axi_arvalid => m.arvalid,
            s_axi_arready => s.arready, s_axi_rdata => s.rdata, s_axi_rresp => rresp,
            s_axi_rvalid => s.rvalid, s_axi_rready => m.rready,
            mute => mute, buzzer => buzzer, level => level);

    p_test : process
        variable d : std_logic_vector(31 downto 0);
        variable errors : integer := 0;
        variable t0, t1 : time;
        variable ones, total : integer;
        variable changes : integer;
        variable last : std_logic_vector(7 downto 0);
    begin
        rstn <= '0';
        wait for 100 ns;
        rstn <= '1';

        axil_read(clk, m, s, 16#08#, d);
        assert d = x"52564155" report "ID incorrecto" severity error;

        -- 1. voz 0: 1 kHz, pulso 50 %, volumen máximo; maestro 255 ---------------
        axil_write(clk, m, s, 16#00#, x"0000FF01");
        axil_write(clk, m, s, 16#10#, fw(1000.0));
        axil_write(clk, m, s, 16#18#, x"00000080");
        axil_write(clk, m, s, 16#14#, x"000000FF");
        axil_write(clk, m, s, 16#1C#, x"00000000");     -- reinicia la fase

        wait until unsigned(level) > 128;
        wait until unsigned(level) < 128;
        wait until unsigned(level) > 128;
        t0 := now;
        wait until unsigned(level) < 128;
        wait until unsigned(level) > 128;
        t1 := now;
        report "Periodo voz 0 = " & time'image(t1 - t0);
        if abs((t1 - t0) - 1 ms) > 2 us then
            errors := errors + 1;
            report "periodo incorrecto" severity error;
        end if;

        -- 2. ciclo de trabajo del PWM durante la parte alta del pulso ------------
        wait until unsigned(level) > 128;
        wait for 20 us;
        ones := 0; total := 0;
        for i in 0 to 2559 loop                        -- 10 periodos de PWM
            wait until rising_edge(clk);
            if buzzer = '1' then ones := ones + 1; end if;
            total := total + 1;
        end loop;
        report "Nivel = " & integer'image(to_integer(unsigned(level))) &
               ", ciclo PWM medido = " & integer'image(ones * 256 / total) & "/256";
        if abs(ones * 256 / total - to_integer(unsigned(level))) > 2 then
            errors := errors + 1;
            report "ciclo de trabajo del PWM incorrecto" severity error;
        end if;

        -- 3. modo directo: cuadrada de 1 kHz en el pin ---------------------------
        axil_write(clk, m, s, 16#00#, x"0000FF03");
        wait until rising_edge(buzzer);
        t0 := now;
        wait until falling_edge(buzzer);
        wait until rising_edge(buzzer);
        t1 := now;
        report "Periodo en modo directo = " & time'image(t1 - t0);
        if abs((t1 - t0) - 1 ms) > 2 us then
            errors := errors + 1;
            report "modo directo incorrecto" severity error;
        end if;

        -- 4. MUTE desde VIO -------------------------------------------------------
        mute <= '1';
        wait for 100 ns;
        ones := 0;
        for i in 0 to 99999 loop                      -- 1 ms
            wait until rising_edge(clk);
            if buzzer = '1' then ones := ones + 1; end if;
        end loop;
        if ones /= 0 then
            errors := errors + 1;
            report "MUTE no silencia" severity error;
        end if;
        axil_read(clk, m, s, 16#04#, d);
        assert d(0) = '1' report "STATUS.MUTE no refleja la entrada" severity error;
        mute <= '0';
        report "OK mute";

        -- 5. ruido ------------------------------------------------------------------
        axil_write(clk, m, s, 16#00#, x"0000FF01");
        axil_write(clk, m, s, 16#14#, x"00000000");     -- voz 0 en silencio
        axil_write(clk, m, s, 16#40#, fw(200000.0));    -- reloj del LFSR (200 kHz)
        axil_write(clk, m, s, 16#44#, x"000000C0");
        changes := 0;
        last := level;
        for i in 0 to 199999 loop                     -- 2 ms
            wait until rising_edge(clk);
            if level /= last then changes := changes + 1; end if;
            last := level;
        end loop;
        report "Cambios de nivel con ruido en 2 ms: " & integer'image(changes);
        if changes < 5 then
            errors := errors + 1;
            report "el ruido no cambia" severity error;
        end if;

        if errors = 0 then
            report "TB_RV_AUDIO: PASA" severity note;
        else
            report "TB_RV_AUDIO: FALLA con " & integer'image(errors) & " errores" severity failure;
        end if;
        done <= true;
        wait;
    end process;
end architecture;
