--------------------------------------------------------------------------------
-- rv_lcd_core.vhd
-- Controlador de la pantalla ST7735S (128x128, RGB565) de la booster.
--
-- Idea: la CPU dibuja cada frame en DDR, lo copia a un framebuffer en BRAM de
-- este IP y escribe PRESENT. Desde ahí el hardware envía solo el frame por SPI
-- (comandos CASET/RASET/RAMWR + 32 KB de píxeles) sin usar la CPU.
--
-- Doble buffer: hay dos framebuffers en BRAM. La CPU siempre escribe en el
-- buffer "trasero"; PRESENT los intercambia apenas termina el envío en curso,
-- así nunca se transmite un frame a medio dibujar.
--
-- Mapa de registros (offset en bytes):
--   0x00 CTRL    RW  [0] LCD_RST_N (pin de reset), [1] IRQ_EN,
--                    [15:8] SCK_HALF: ciclos de 100 MHz por medio periodo de SCK
--                           (2 -> 25 MHz, 4 -> 12.5 MHz). Mínimo 1.
--   0x04 STATUS  R   [0] BUSY (motor SPI ocupado o byte en cola),
--                    [1] FRAME_BUSY, [2] PRESENT_PENDING,
--                    [3] FRAME_DONE (pegajoso), [4] FRONT_SEL, [31:16] frames
--                W   escribir 1 en [3] limpia FRAME_DONE (y la interrupción)
--   0x08 CMD     W   [7:0] byte, [8] D/C. Envía un byte suelto (inicialización).
--                    Se ignora si CMD_BUSY o FRAME_BUSY = 1.
--   0x0C PRESENT W   cualquier escritura: intercambia buffers y envía el frame
--   0x10 OFFSET  RW  [7:0] X_OFF, [15:8] Y_OFF (desfase del panel, def. 2 y 1)
--   0x14 ID      R   0x52564C43 ("RVLC")
--   0x8000-0xFFFF W  framebuffer trasero: palabra i = píxeles 2i (bits 15:0)
--                    y 2i+1 (bits 31:16), fila por fila, RGB565.
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity rv_lcd_core is
    port (
        clk      : in  std_logic;
        rstn     : in  std_logic;
        -- bus de registros (desde rv_axil_slave, ADDR_W = 16)
        wr_en    : in  std_logic;
        wr_addr  : in  unsigned(13 downto 0);
        wr_data  : in  std_logic_vector(31 downto 0);
        wr_strb  : in  std_logic_vector(3 downto 0);
        rd_en    : in  std_logic;
        rd_addr  : in  unsigned(13 downto 0);
        rd_data  : out std_logic_vector(31 downto 0);
        -- interrupción de fin de frame
        irq      : out std_logic;
        -- pines de la pantalla
        lcd_sck  : out std_logic;
        lcd_mosi : out std_logic;
        lcd_cs_n : out std_logic;
        lcd_dc   : out std_logic;
        lcd_rst_n: out std_logic
    );
end entity;

architecture rtl of rv_lcd_core is
    constant HDR_BYTES  : integer := 11;             -- CASET(5) + RASET(5) + RAMWR(1)
    constant PIX_BYTES  : integer := 128 * 128 * 2;  -- 32768
    constant LAST_BYTE  : integer := HDR_BYTES + PIX_BYTES - 1;
    constant ID_VALUE   : std_logic_vector(31 downto 0) := x"52564C43";

    -- Framebuffer: 2 x 8192 palabras de 32 bits (16 BRAM36)
    type ram_t is array (0 to 16383) of std_logic_vector(31 downto 0);
    signal ram : ram_t;
    attribute ram_style : string;
    attribute ram_style of ram : signal is "block";

    signal ram_we    : std_logic;
    signal ram_waddr : unsigned(13 downto 0);
    signal ram_raddr : unsigned(13 downto 0);
    signal ram_dout  : std_logic_vector(31 downto 0) := (others => '0');

    -- registros
    signal rst_n_r   : std_logic := '1';
    signal irq_en    : std_logic := '0';
    signal sck_half  : unsigned(7 downto 0) := to_unsigned(2, 8);
    signal x_off     : unsigned(7 downto 0) := to_unsigned(2, 8);
    signal y_off     : unsigned(7 downto 0) := to_unsigned(1, 8);
    signal front_sel : std_logic := '0';
    signal pending   : std_logic := '0';
    signal done_flag : std_logic := '0';
    signal frames    : unsigned(15 downto 0) := (others => '0');
    signal cmd_req   : std_logic := '0';
    signal cmd_byte  : std_logic_vector(8 downto 0) := (others => '0');

    -- motor SPI
    type st_t is (S_IDLE, S_LOW, S_HIGH, S_CS_HIGH);
    signal st        : st_t := S_IDLE;
    signal frame_mode: std_logic := '0';     -- '1' enviando frame, '0' byte suelto
    signal shreg     : std_logic_vector(7 downto 0) := (others => '0');
    signal bitn      : unsigned(2 downto 0) := (others => '0');
    signal hcnt      : unsigned(7 downto 0) := (others => '0');
    signal bcount    : unsigned(15 downto 0) := (others => '0');  -- byte actual
    signal sck_r, mosi_r, cs_r, dc_r : std_logic := '0';

    -- byte siguiente del frame (combinacional, ver p_next)
    signal nidx      : unsigned(15 downto 0);
    signal pidx      : unsigned(15 downto 0);
    signal next_byte : std_logic_vector(7 downto 0);
    signal next_dc   : std_logic;
begin
    lcd_sck   <= sck_r;
    lcd_mosi  <= mosi_r;
    lcd_cs_n  <= cs_r;
    lcd_dc    <= dc_r;
    lcd_rst_n <= rst_n_r;
    irq       <= done_flag and irq_en;

    ----------------------------------------------------------------------------
    -- BRAM de doble puerto: A escribe la CPU (siempre al buffer trasero),
    -- B lee el motor SPI (buffer delantero). Escritura por bytes (wstrb).
    ----------------------------------------------------------------------------
    ram_we    <= wr_en and wr_addr(13);                     -- región 0x8000-0xFFFF
    ram_waddr <= (not front_sel) & wr_addr(12 downto 0);

    p_ram : process(clk)
    begin
        if rising_edge(clk) then
            if ram_we = '1' then
                for i in 0 to 3 loop
                    if wr_strb(i) = '1' then
                        ram(to_integer(ram_waddr))(8*i+7 downto 8*i) <= wr_data(8*i+7 downto 8*i);
                    end if;
                end loop;
            end if;
            ram_dout <= ram(to_integer(ram_raddr));
        end if;
    end process;

    ----------------------------------------------------------------------------
    -- Byte siguiente del frame. Mientras se transmite el byte bcount, la BRAM
    -- ya apunta a la palabra del byte bcount+1, así que al terminar el byte
    -- actual el dato está listo y no hay pausas entre bytes.
    --   bytes 0..10 : 2A 00 x0 00 x1 | 2B 00 y0 00 y1 | 2C
    --   bytes 11..  : píxeles, MSB primero (palabra: [15:8],[7:0],[31:24],[23:16])
    ----------------------------------------------------------------------------
    nidx      <= bcount + 1;
    pidx      <= nidx - HDR_BYTES;
    ram_raddr <= front_sel & pidx(14 downto 2);

    p_next : process(nidx, pidx, ram_dout, x_off, y_off)
    begin
        next_dc <= '1';
        case to_integer(nidx) is
            when 0      => next_byte <= x"2A"; next_dc <= '0';
            when 1 | 3  => next_byte <= x"00";
            when 2      => next_byte <= std_logic_vector(x_off);
            when 4      => next_byte <= std_logic_vector(x_off + 127);
            when 5      => next_byte <= x"2B"; next_dc <= '0';
            when 6 | 8  => next_byte <= x"00";
            when 7      => next_byte <= std_logic_vector(y_off);
            when 9      => next_byte <= std_logic_vector(y_off + 127);
            when 10     => next_byte <= x"2C"; next_dc <= '0';
            when others =>
                case pidx(1 downto 0) is
                    when "00"   => next_byte <= ram_dout(15 downto 8);
                    when "01"   => next_byte <= ram_dout(7 downto 0);
                    when "10"   => next_byte <= ram_dout(31 downto 24);
                    when others => next_byte <= ram_dout(23 downto 16);
                end case;
        end case;
    end process;

    ----------------------------------------------------------------------------
    -- Registros + máquina de estados del SPI (modo 0: SCK en reposo bajo,
    -- el dato cambia con SCK en bajo y la pantalla lo captura en el flanco
    -- de subida).
    ----------------------------------------------------------------------------
    p_main : process(clk)
        variable present_now : std_logic;
    begin
        if rising_edge(clk) then
            if rstn = '0' then
                rst_n_r   <= '1';
                irq_en    <= '0';
                sck_half  <= to_unsigned(2, 8);
                x_off     <= to_unsigned(2, 8);
                y_off     <= to_unsigned(1, 8);
                front_sel <= '0';
                pending   <= '0';
                done_flag <= '0';
                frames    <= (others => '0');
                cmd_req   <= '0';
                st        <= S_IDLE;
                frame_mode<= '0';
                sck_r     <= '0';
                mosi_r    <= '0';
                cs_r      <= '1';
                dc_r      <= '1';
                bcount    <= (others => '0');
                rd_data   <= (others => '0');
            else
                ------------------------------------------------------------------
                -- escrituras desde la CPU
                ------------------------------------------------------------------
                if wr_en = '1' and wr_addr(13) = '0' then
                    case to_integer(wr_addr(5 downto 0)) is
                        when 0 =>      -- CTRL
                            rst_n_r <= wr_data(0);
                            irq_en  <= wr_data(1);
                            if unsigned(wr_data(15 downto 8)) /= 0 then
                                sck_half <= unsigned(wr_data(15 downto 8));
                            end if;
                        when 1 =>      -- STATUS (W1C de FRAME_DONE)
                            if wr_data(3) = '1' then
                                done_flag <= '0';
                            end if;
                        when 2 =>      -- CMD
                            if st = S_IDLE and cmd_req = '0' then
                                cmd_req  <= '1';
                                cmd_byte <= wr_data(8 downto 0);
                            end if;
                        when 3 =>      -- PRESENT
                            pending <= '1';
                        when 4 =>      -- OFFSET
                            x_off <= unsigned(wr_data(7 downto 0));
                            y_off <= unsigned(wr_data(15 downto 8));
                        when others => null;
                    end case;
                end if;

                ------------------------------------------------------------------
                -- lecturas (latencia 1)
                ------------------------------------------------------------------
                if rd_en = '1' then
                    rd_data <= (others => '0');
                    case to_integer(rd_addr(5 downto 0)) is
                        when 0 =>
                            rd_data(0) <= rst_n_r;
                            rd_data(1) <= irq_en;
                            rd_data(15 downto 8) <= std_logic_vector(sck_half);
                        when 1 =>
                            -- ocupado mientras el motor no esté en reposo
                            if cmd_req = '1' or st /= S_IDLE then
                                rd_data(0) <= '1';
                            end if;
                            rd_data(1) <= frame_mode;
                            rd_data(2) <= pending;
                            rd_data(3) <= done_flag;
                            rd_data(4) <= front_sel;
                            rd_data(31 downto 16) <= std_logic_vector(frames);
                        when 4 =>
                            rd_data(7 downto 0)  <= std_logic_vector(x_off);
                            rd_data(15 downto 8) <= std_logic_vector(y_off);
                        when 5 =>
                            rd_data <= ID_VALUE;
                        when others => null;
                    end case;
                end if;

                ------------------------------------------------------------------
                -- motor SPI
                ------------------------------------------------------------------
                case st is
                    when S_IDLE =>
                        sck_r <= '0';
                        if cmd_req = '1' then
                            -- byte suelto (comandos de inicialización)
                            cmd_req    <= '0';
                            frame_mode <= '0';
                            cs_r       <= '0';
                            dc_r       <= cmd_byte(8);
                            shreg      <= cmd_byte(7 downto 0);
                            mosi_r     <= cmd_byte(7);
                            bitn       <= "111";
                            hcnt       <= (others => '0');
                            st         <= S_LOW;
                        elsif pending = '1' then
                            -- nuevo frame: el buffer recién escrito pasa adelante
                            pending    <= '0';
                            front_sel  <= not front_sel;
                            frame_mode <= '1';
                            bcount     <= (others => '0');
                            cs_r       <= '0';
                            dc_r       <= '0';
                            shreg      <= x"2A";
                            mosi_r     <= '0';            -- bit 7 de 0x2A
                            bitn       <= "111";
                            hcnt       <= (others => '0');
                            st         <= S_LOW;
                        end if;

                    when S_LOW =>      -- SCK bajo: el dato ya está en MOSI
                        sck_r <= '0';
                        if hcnt >= sck_half - 1 then
                            hcnt  <= (others => '0');
                            sck_r <= '1';
                            st    <= S_HIGH;
                        else
                            hcnt <= hcnt + 1;
                        end if;

                    when S_HIGH =>     -- SCK alto: la pantalla captura el bit
                        if hcnt >= sck_half - 1 then
                            hcnt  <= (others => '0');
                            sck_r <= '0';
                            if bitn /= 0 then
                                -- siguiente bit del mismo byte
                                bitn   <= bitn - 1;
                                shreg  <= shreg(6 downto 0) & '0';
                                mosi_r <= shreg(6);
                                st     <= S_LOW;
                            elsif frame_mode = '1' and bcount /= LAST_BYTE then
                                -- siguiente byte del frame, sin pausa
                                bcount <= nidx;
                                shreg  <= next_byte;
                                mosi_r <= next_byte(7);
                                dc_r   <= next_dc;
                                bitn   <= "111";
                                st     <= S_LOW;
                            else
                                -- fin del byte suelto o del frame
                                st <= S_CS_HIGH;
                                if frame_mode = '1' then
                                    done_flag <= '1';
                                    frames    <= frames + 1;
                                end if;
                            end if;
                        else
                            hcnt <= hcnt + 1;
                        end if;

                    when S_CS_HIGH =>  -- CS arriba unos ciclos entre transferencias
                        cs_r <= '1';
                        frame_mode <= '0';
                        if hcnt >= 7 then
                            hcnt <= (others => '0');
                            st   <= S_IDLE;
                        else
                            hcnt <= hcnt + 1;
                        end if;
                end case;
            end if;
        end if;
    end process;
end architecture;
