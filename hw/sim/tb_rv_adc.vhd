--------------------------------------------------------------------------------
-- tb_rv_adc.vhd
-- Verifica rv_adc contra un modelo del ADC BH2715FV (según su hoja de datos):
--   * CSB en bajo inicia la trama; el canal (bits [5:3] del byte de control,
--     capturado en flancos de subida) vale para la conversión siguiente.
--   * SDOUT cambia en flancos de bajada: 4 ceros, D9..D0, 2 ceros.
--   * SCLK debe quedar entre 0.8 y 3.52 MHz.
-- Cada canal entrega un valor conocido; el canal 5 (micrófono) oscila con una
-- amplitud conocida para verificar el pico a pico.
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.tb_axil_pkg.all;

entity tb_rv_adc is
end entity;

architecture sim of tb_rv_adc is
    signal clk  : std_logic := '0';
    signal rstn : std_logic := '0';
    signal m    : axil_m2s_t := AXIL_IDLE;
    signal s    : axil_s2m_t;
    signal bresp, rresp : std_logic_vector(1 downto 0);
    signal sclk, cs_n, sdin, sdout : std_logic;
    signal mic_level : std_logic_vector(9 downto 0);
    signal done : boolean := false;

    type vals_t is array (0 to 7) of integer;
    constant CH_VAL : vals_t := (512, 300, 700, 1023, 0, 0, 123, 900);
    constant MIC_CENTER : integer := 500;
    constant MIC_AMP    : integer := 150;     -- pico a pico esperado = 300
    signal mic_toggle   : std_logic := '0';

    signal min_period : time := 1 sec;
begin
    clk <= not clk after 5 ns when not done;

    dut : entity work.rv_adc
        port map (
            s_axi_aclk => clk, s_axi_aresetn => rstn,
            s_axi_awaddr => m.awaddr(6 downto 0), s_axi_awprot => "000", s_axi_awvalid => m.awvalid,
            s_axi_awready => s.awready, s_axi_wdata => m.wdata, s_axi_wstrb => m.wstrb,
            s_axi_wvalid => m.wvalid, s_axi_wready => s.wready, s_axi_bresp => bresp,
            s_axi_bvalid => s.bvalid, s_axi_bready => m.bready,
            s_axi_araddr => m.araddr(6 downto 0), s_axi_arprot => "000", s_axi_arvalid => m.arvalid,
            s_axi_arready => s.arready, s_axi_rdata => s.rdata, s_axi_rresp => rresp,
            s_axi_rvalid => s.rvalid, s_axi_rready => m.rready,
            mic_level => mic_level,
            adc_sclk => sclk, adc_cs_n => cs_n, adc_sdin => sdin, adc_sdout => sdout);

    -- Modelo del BH2715FV ---------------------------------------------------------
    p_adc : process
        variable ctrl     : std_logic_vector(7 downto 0);
        variable sel_ch   : integer := 0;      -- canal elegido en la trama anterior
        variable conv     : std_logic_vector(15 downto 0);
        variable value    : integer;
        variable nrise    : integer;
        variable t_last   : time := 0 ns;
    begin
        sdout <= 'Z';
        wait until falling_edge(cs_n);
        -- valor convertido en esta trama (canal pedido en la anterior)
        value := CH_VAL(sel_ch);
        if sel_ch = 5 then
            if mic_toggle = '1' then value := MIC_CENTER + MIC_AMP;
            else                     value := MIC_CENTER - MIC_AMP; end if;
            mic_toggle <= not mic_toggle;
        end if;
        conv  := "0000" & std_logic_vector(to_unsigned(value, 10)) & "00";
        nrise := 0;
        sdout <= conv(15);                      -- primer bit tras tEN
        while nrise < 16 loop
            wait until rising_edge(sclk) or rising_edge(cs_n);
            exit when cs_n = '1';
            if t_last /= 0 ns and now - t_last < min_period then
                min_period <= now - t_last;
            end if;
            t_last := now;
            if nrise < 8 then
                ctrl(7 - nrise) := sdin;
            end if;
            nrise := nrise + 1;
            if nrise < 16 then
                wait until falling_edge(sclk);
                sdout <= conv(15 - nrise) after 20 ns;   -- tDACC
            end if;
        end loop;
        sel_ch := to_integer(unsigned(ctrl(5 downto 3)));
        wait until rising_edge(cs_n);
        t_last := 0 ns;
    end process;

    p_test : process
        variable d : std_logic_vector(31 downto 0);
        variable errors : integer := 0;
        variable cnt0, cnt1 : unsigned(31 downto 0);
    begin
        rstn <= '0';
        wait for 100 ns;
        rstn <= '1';

        axil_read(clk, m, s, 16#0C#, d);
        assert d = x"52564144" report "ID incorrecto" severity error;

        -- se dejan pasar varias rondas completas
        wait for 3 ms;   -- ~66 muestras por canal: el IIR (alfa 1/8) ya convergió

        for ch in 0 to 7 loop
            axil_read(clk, m, s, 16#20# + 4*ch, d);
            if ch /= 5 and to_integer(unsigned(d(9 downto 0))) /= CH_VAL(ch) then
                errors := errors + 1;
                report "RAW canal " & integer'image(ch) & " = " &
                       integer'image(to_integer(unsigned(d(9 downto 0)))) &
                       " (esperado " & integer'image(CH_VAL(ch)) & ")" severity error;
            end if;
            axil_read(clk, m, s, 16#40# + 4*ch, d);
            if ch /= 5 and abs(to_integer(unsigned(d(9 downto 0))) - CH_VAL(ch)) > 2 then
                errors := errors + 1;
                report "FILT canal " & integer'image(ch) & " = " &
                       integer'image(to_integer(unsigned(d(9 downto 0)))) severity error;
            end if;
        end loop;
        report "OK canales RAW/FILT";

        -- frecuencia de SCLK dentro de la hoja de datos (periodo >= 284 ns)
        report "Periodo mínimo de SCLK = " & time'image(min_period);
        if min_period < 284 ns or min_period > 1250 ns then
            errors := errors + 1;
            report "SCLK fuera de 0.8-3.52 MHz" severity error;
        end if;

        -- tasa de tramas
        axil_read(clk, m, s, 16#04#, d); cnt0 := unsigned(d);
        wait for 100 us;
        axil_read(clk, m, s, 16#04#, d); cnt1 := unsigned(d);
        report "Tramas en 100 us: " & integer'image(to_integer(cnt1 - cnt0)) &
               " (~" & integer'image(to_integer(cnt1 - cnt0) * 10 / 8) & " kS/s por canal)";

        -- micrófono: esperar al menos dos ventanas de 512 muestras
        wait for 50 ms;
        axil_read(clk, m, s, 16#08#, d);
        report "MIC_P2P = " & integer'image(to_integer(unsigned(d(9 downto 0)))) &
               ", ventanas = " & integer'image(to_integer(unsigned(d(31 downto 16))));
        if to_integer(unsigned(d(9 downto 0))) /= 2 * MIC_AMP then
            errors := errors + 1;
            report "pico a pico del micrófono incorrecto" severity error;
        end if;

        if errors = 0 then
            report "TB_RV_ADC: PASA" severity note;
        else
            report "TB_RV_ADC: FALLA con " & integer'image(errors) & " errores" severity failure;
        end if;
        done <= true;
        wait;
    end process;
end architecture;
