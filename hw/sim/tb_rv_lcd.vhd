--------------------------------------------------------------------------------
-- tb_rv_lcd.vhd
-- Verifica el IP rv_lcd con un modelo SPI de la ST7735 que registra cada byte
-- (y su bit D/C) en el flanco de subida de SCK:
--   1. Un comando suelto (0x11, D/C=0).
--   2. Un frame completo: cabecera CASET/RASET/RAMWR con los offsets y los
--      32768 bytes de píxeles en el orden correcto.
--   3. Doble buffer: el segundo frame sale del otro buffer.
--   4. Interrupción FRAME_DONE y su limpieza (W1C).
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.tb_axil_pkg.all;

entity tb_rv_lcd is
end entity;

architecture sim of tb_rv_lcd is
    signal clk  : std_logic := '0';
    signal rstn : std_logic := '0';
    signal m    : axil_m2s_t := AXIL_IDLE;
    signal s    : axil_s2m_t;
    signal irq, sck, mosi, cs_n, dc, rst_n : std_logic;
    signal bresp, rresp : std_logic_vector(1 downto 0);

    -- bytes capturados por el modelo de la pantalla
    type byte_log_t is array (0 to 32800) of std_logic_vector(8 downto 0);
    shared variable log : byte_log_t;
    signal nbytes : integer := 0;
    signal clear_log : std_logic := '0';

    signal done : boolean := false;

    function pix_value(frame : integer; p : integer) return std_logic_vector is
    begin
        -- patrón distinto por frame para detectar el buffer equivocado
        return std_logic_vector(to_unsigned((p * 7 + frame * 12345) mod 65536, 16));
    end function;
begin
    clk <= not clk after 5 ns when not done;

    dut : entity work.rv_lcd
        port map (
            s_axi_aclk => clk, s_axi_aresetn => rstn,
            s_axi_awaddr => m.awaddr, s_axi_awprot => "000", s_axi_awvalid => m.awvalid,
            s_axi_awready => s.awready, s_axi_wdata => m.wdata, s_axi_wstrb => m.wstrb,
            s_axi_wvalid => m.wvalid, s_axi_wready => s.wready, s_axi_bresp => bresp,
            s_axi_bvalid => s.bvalid, s_axi_bready => m.bready,
            s_axi_araddr => m.araddr, s_axi_arprot => "000", s_axi_arvalid => m.arvalid,
            s_axi_arready => s.arready, s_axi_rdata => s.rdata, s_axi_rresp => rresp,
            s_axi_rvalid => s.rvalid, s_axi_rready => m.rready,
            irq => irq, lcd_sck => sck, lcd_mosi => mosi, lcd_cs_n => cs_n,
            lcd_dc => dc, lcd_rst_n => rst_n);

    -- Modelo SPI de la ST7735: captura en el flanco de subida de SCK con CS bajo
    p_lcd_model : process
        variable sh   : std_logic_vector(7 downto 0);
        variable nbit : integer := 0;
        variable n    : integer := 0;
    begin
        wait until rising_edge(sck) or falling_edge(cs_n) or clear_log'event;
        if clear_log'event then
            n := 0; nbit := 0; nbytes <= 0;
        elsif falling_edge(cs_n) then
            nbit := 0;
        elsif cs_n = '0' then
            sh := sh(6 downto 0) & mosi;
            nbit := nbit + 1;
            if nbit = 8 then
                log(n) := dc & sh;
                n := n + 1;
                nbytes <= n;
                nbit := 0;
            end if;
        end if;
    end process;

    p_test : process
        variable d : std_logic_vector(31 downto 0);
        variable errors : integer := 0;
        variable w : std_logic_vector(31 downto 0);
        variable p : integer;
        variable expect : std_logic_vector(8 downto 0);
        type hdr_t is array (0 to 10) of std_logic_vector(8 downto 0);
        constant HDR : hdr_t := ('0' & x"2A", '1' & x"00", '1' & x"02", '1' & x"00", '1' & x"81",
                                 '0' & x"2B", '1' & x"00", '1' & x"01", '1' & x"00", '1' & x"80",
                                 '0' & x"2C");

        procedure fill_frame(frame : integer) is
        begin
            for i in 0 to 8191 loop
                w := pix_value(frame, 2*i+1) & pix_value(frame, 2*i);
                axil_write(clk, m, s, 16#8000# + 4*i, w);
            end loop;
        end procedure;

        procedure check_frame(frame : integer) is
            variable px : std_logic_vector(15 downto 0);
        begin
            assert nbytes = 11 + 32768
                report "frame " & integer'image(frame) & ": bytes = " & integer'image(nbytes)
                severity error;
            for i in 0 to 10 loop
                if log(i) /= HDR(i) then
                    errors := errors + 1;
                    report "cabecera byte " & integer'image(i) & " incorrecto" severity error;
                end if;
            end loop;
            for k in 0 to 32767 loop
                p  := k / 2;
                px := pix_value(frame, p);
                if k mod 2 = 0 then expect := '1' & px(15 downto 8);
                else                expect := '1' & px(7 downto 0); end if;
                if log(11 + k) /= expect then
                    errors := errors + 1;
                    if errors < 10 then
                        report "frame " & integer'image(frame) & " byte de píxel " & integer'image(k) &
                               " incorrecto" severity error;
                    end if;
                end if;
            end loop;
        end procedure;
    begin
        rstn <= '0';
        wait for 100 ns;
        rstn <= '1';
        wait for 50 ns;

        axil_read(clk, m, s, 16#14#, d);
        assert d = x"52564C43" report "ID incorrecto" severity error;

        -- SCK a 50 MHz (SCK_HALF=1) para simular rápido, IRQ habilitada, RST_N=1
        axil_write(clk, m, s, 16#00#, x"00000103");

        -- 1. comando suelto ------------------------------------------------------
        clear_log <= not clear_log; wait for 1 ns;
        axil_write(clk, m, s, 16#08#, x"00000011");
        loop
            axil_read(clk, m, s, 16#04#, d);
            exit when d(0) = '0';
        end loop;
        assert nbytes = 1 and log(0) = '0' & x"11" report "comando suelto incorrecto" severity error;
        report "OK comando suelto";

        -- 2. primer frame --------------------------------------------------------
        fill_frame(1);
        clear_log <= not clear_log; wait for 1 ns;
        axil_write(clk, m, s, 16#0C#, x"00000001");
        -- mientras se envía el frame 1, la CPU ya escribe el frame 2
        fill_frame(2);
        wait until irq = '1';
        check_frame(1);
        report "OK frame 1 (errores acumulados: " & integer'image(errors) & ")";

        axil_read(clk, m, s, 16#04#, d);
        assert d(3) = '1' and unsigned(d(31 downto 16)) = 1 report "STATUS tras frame 1" severity error;
        axil_write(clk, m, s, 16#04#, x"00000008");        -- limpia FRAME_DONE
        wait for 20 ns;
        assert irq = '0' report "IRQ no se limpió" severity error;

        -- 3. segundo frame (otro buffer) ------------------------------------------
        clear_log <= not clear_log; wait for 1 ns;
        axil_write(clk, m, s, 16#0C#, x"00000001");
        wait until irq = '1';
        check_frame(2);
        report "OK frame 2 (errores acumulados: " & integer'image(errors) & ")";

        if errors = 0 then
            report "TB_RV_LCD: PASA" severity note;
        else
            report "TB_RV_LCD: FALLA con " & integer'image(errors) & " errores" severity failure;
        end if;
        done <= true;
        wait;
    end process;
end architecture;
