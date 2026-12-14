// ============================================================================
// Copyright (c) 2014 by Terasic Technologies Inc.
// ============================================================================
//
// Permission:
//
//   Terasic grants permission to use and modify this code for use
//   in synthesis for all Terasic Development Boards and Altera Development 
//   Kits made by Terasic.  Other use of this code, including the selling 
//   ,duplication, or modification of any portion is strictly prohibited.
//
// Disclaimer:
//
//   This VHDL/Verilog or C/C++ source code is intended as a design reference
//   which illustrates how these types of functions can be implemented.
//   It is the user's responsibility to verify their design for
//   consistency and functionality through the use of formal
//   verification methods.  Terasic provides no warranty regarding the use 
//   or functionality of this code.
//
// ============================================================================
//           
//  Terasic Technologies Inc
//  9F., No.176, Sec.2, Gongdao 5th Rd, East Dist, Hsinchu City, 30070. Taiwan
//  
//  
//                     web: http://www.terasic.com/  
//                     email: support@terasic.com
//
// ============================================================================
//Date:  Thu Dec  4 10:07:47 2014
// ============================================================================

`define ENABLE_HPS


module DE0_Nano_SoC_golden_top(

      ///////// ADC /////////
      output             ADC_CONVST,
      output             ADC_SCK,
      output             ADC_SDI,
      input              ADC_SDO,

      ///////// ARDUINO /////////
      inout       [15:0] ARDUINO_IO,
      inout              ARDUINO_RESET_N,

      ///////// FPGA /////////
      input              FPGA_CLK1_50,
      input              FPGA_CLK2_50,
      input              FPGA_CLK3_50,

      ///////// GPIO /////////
      inout        [35:0] GPIO_0,
      output       [35:0] GPIO_1,

`ifdef ENABLE_HPS
      ///////// HPS /////////
      inout              HPS_CONV_USB_N,
      output      [14:0] HPS_DDR3_ADDR,
      output      [2:0]  HPS_DDR3_BA,
      output             HPS_DDR3_CAS_N,
      output             HPS_DDR3_CKE,
      output             HPS_DDR3_CK_N,
      output             HPS_DDR3_CK_P,
      output             HPS_DDR3_CS_N,
      output      [3:0]  HPS_DDR3_DM,
      inout       [31:0] HPS_DDR3_DQ,
      inout       [3:0]  HPS_DDR3_DQS_N,
      inout       [3:0]  HPS_DDR3_DQS_P,
      output             HPS_DDR3_ODT,
      output             HPS_DDR3_RAS_N,
      output             HPS_DDR3_RESET_N,
      input              HPS_DDR3_RZQ,
      output             HPS_DDR3_WE_N,
      output             HPS_ENET_GTX_CLK,
      inout              HPS_ENET_INT_N,
      output             HPS_ENET_MDC,
      inout              HPS_ENET_MDIO,
      input              HPS_ENET_RX_CLK,
      input       [3:0]  HPS_ENET_RX_DATA,
      input              HPS_ENET_RX_DV,
      output      [3:0]  HPS_ENET_TX_DATA,
      output             HPS_ENET_TX_EN,
      inout              HPS_GSENSOR_INT,
      inout              HPS_I2C0_SCLK,
      inout              HPS_I2C0_SDAT,
      inout              HPS_I2C1_SCLK,
      inout              HPS_I2C1_SDAT,
      inout              HPS_KEY,
      inout              HPS_LED,
      inout              HPS_LTC_GPIO,
      output             HPS_SD_CLK,
      inout              HPS_SD_CMD,
      inout       [3:0]  HPS_SD_DATA,
      output             HPS_SPIM_CLK,
      input              HPS_SPIM_MISO,
      output             HPS_SPIM_MOSI,
      inout              HPS_SPIM_SS,
      input              HPS_UART_RX,
      output             HPS_UART_TX,
      input              HPS_USB_CLKOUT,
      inout       [7:0]  HPS_USB_DATA,
      input              HPS_USB_DIR,
      input              HPS_USB_NXT,
      output             HPS_USB_STP,
`endif /*ENABLE_HPS*/

      ///////// KEY /////////
      input       [1:0]  KEY,

      ///////// LED /////////
      output      [7:0]  LED,

      ///////// SW /////////
      input       [3:0]  SW
);


//=======================================================
//  REG/WIRE declarations
//=======================================================
// S11: pwm_raw = saída das 20 Terasic; pwm_safe = saída do medula (corte do watchdog e cabeça própria) -> pinos.
wire [19:0]	pwm_raw, pwm_safe;
//////////LegRF//////////
assign  GPIO_1[9] = pwm_safe[0];
assign  GPIO_1[10] = pwm_safe[1];
assign  GPIO_1[11] = pwm_safe[2];
//////////LegRM////////////
assign  GPIO_1[17] = pwm_safe[3];
assign  GPIO_1[16] = pwm_safe[4];
assign  GPIO_1[15] = pwm_safe[5];
//////////LegRB////////////
assign  GPIO_1[14] = pwm_safe[6];
assign  GPIO_1[13] = pwm_safe[7];
assign  GPIO_1[12] = pwm_safe[8];
//////////LegLF////////////
assign  GPIO_1[2] = pwm_safe[9];
assign  GPIO_1[1] = pwm_safe[10];
assign  GPIO_1[0] = pwm_safe[11];
//////////LegLM////////////
assign  GPIO_1[18] = pwm_safe[12];
assign  GPIO_1[19] = pwm_safe[13];
assign  GPIO_1[20] = pwm_safe[14];
//////////LegLB////////////
assign  GPIO_1[21] = pwm_safe[15];
assign  GPIO_1[22] = pwm_safe[16];
assign  GPIO_1[23] = pwm_safe[17];

// ---------------------------------------------------------------------------------------------
// S08 (aracno-fpga): cabeça nas portas 3/4 da Servo Motor Card (GPIO_1[3]/[4]); display e
// periféricos no GPIO_0 (JP1). Ver docs/20-Specs/S08-fpga-gpio0-display-cabeca.md.
// (pwm18/19 da cabeça: pwm_raw[18]/[19] -> medula -> pwm_safe[18]/[19])
wire [7:0]  pio_lcd_out;          // bit0 D/C, bit1 RST (1 = liberado), bit2/3 XSHUT ToF
wire        lcd_sclk, lcd_mosi, lcd_ss_n;
assign  GPIO_1[3]  = pwm_safe[18];   // SMK porta 3: pan
assign  GPIO_1[4]  = pwm_safe[19];   // SMK porta 4: tilt
assign  GPIO_0[0]  = lcd_sclk;    // JP1 pino 1: display CLK
assign  GPIO_0[1]  = lcd_mosi;    // JP1 pino 2: display MOSI
assign  GPIO_0[2]  = lcd_ss_n;    // JP1 pino 3: display CS
assign  GPIO_0[3]  = pio_lcd_out[0]; // JP1 pino 4: display D/C
assign  GPIO_0[4]  = pio_lcd_out[1]; // JP1 pino 5: display RST
assign  GPIO_0[6]  = pio_lcd_out[2]; // JP1 pino 7: XSHUT ToF frontal
assign  GPIO_0[7]  = pio_lcd_out[3]; // JP1 pino 8: XSHUT ToF chão
// GPIO_0[5] (pino 6) = MISO, GPIO_0[8] (pino 9) = PIR, GPIO_0[9] (pino 10) = botão: entradas (alta impedância)

// ---------------------------------------------------------------------------------------------
// S09 (aracno-fpga): câmera OV7670 no JP1 pinos 13–28. Ver docs/20-Specs/S09-camera-ov7670.md.
//   pino 13 GPIO_0[10] SIOC · 14 [11] SIOD   (SCCB open-drain: o PIO só puxa para 0; pull-up 4,7 kΩ)
//   pino 15 [12] VSYNC · 16 [13] HREF · 17 [14] PCLK · 18 [15] XCLK
//   pinos 19–26 [16..23] D0..D7 · 27 [24] RESET_N · 28 [25] PWDN
wire [3:0] pio_cam_out;            // bit0 SIOC_LOW, bit1 SIOD_LOW, bit2 RESET_N, bit3 PWDN
reg  [1:0] xclk_div;
always @(posedge FPGA_CLK1_50) xclk_div <= xclk_div + 2'd1;
assign  GPIO_0[15] = xclk_div[1];                    // XCLK = 50 MHz / 4 = 12,5 MHz
assign  GPIO_0[10] = pio_cam_out[0] ? 1'b0 : 1'bz;   // SIOC
assign  GPIO_0[11] = pio_cam_out[1] ? 1'b0 : 1'bz;   // SIOD
assign  GPIO_0[24] = pio_cam_out[2];                 // RESET_N
assign  GPIO_0[25] = pio_cam_out[3];                 // PWDN


//=======================================================
//  Structural coding
//=======================================================


    soc_system u0 (
			//Clock&Reset
        .clk_clk                               (FPGA_CLK1_50 ),                               //                            clk.clk
        .reset_reset_n                         (1'b1         ),                         //                          reset.reset_n
        //HPS ddr3
		  .memory_mem_a                          ( HPS_DDR3_ADDR),                       //                memory.mem_a
        .memory_mem_ba                         ( HPS_DDR3_BA),                         //                .mem_ba
        .memory_mem_ck                         ( HPS_DDR3_CK_P),                       //                .mem_ck
        .memory_mem_ck_n                       ( HPS_DDR3_CK_N),                       //                .mem_ck_n
        .memory_mem_cke                        ( HPS_DDR3_CKE),                        //                .mem_cke
        .memory_mem_cs_n                       ( HPS_DDR3_CS_N),                       //                .mem_cs_n
        .memory_mem_ras_n                      ( HPS_DDR3_RAS_N),                      //                .mem_ras_n
        .memory_mem_cas_n                      ( HPS_DDR3_CAS_N),                      //                .mem_cas_n
        .memory_mem_we_n                       ( HPS_DDR3_WE_N),                       //                .mem_we_n
        .memory_mem_reset_n                    ( HPS_DDR3_RESET_N),                    //                .mem_reset_n
        .memory_mem_dq                         ( HPS_DDR3_DQ),                         //                .mem_dq
        .memory_mem_dqs                        ( HPS_DDR3_DQS_P),                      //                .mem_dqs
        .memory_mem_dqs_n                      ( HPS_DDR3_DQS_N),                      //                .mem_dqs_n
        .memory_mem_odt                        ( HPS_DDR3_ODT),                        //                .mem_odt
        .memory_mem_dm                         ( HPS_DDR3_DM),                         //                .mem_dm
        .memory_oct_rzqin                      ( HPS_DDR3_RZQ),                        //                .oct_rzqin                                  
		  //HPS ethernet		
	     .hps_0_hps_io_hps_io_emac1_inst_TX_CLK ( HPS_ENET_GTX_CLK),       //                             hps_0_hps_io.hps_io_emac1_inst_TX_CLK
        .hps_0_hps_io_hps_io_emac1_inst_TXD0   ( HPS_ENET_TX_DATA[0] ),   //                             .hps_io_emac1_inst_TXD0
        .hps_0_hps_io_hps_io_emac1_inst_TXD1   ( HPS_ENET_TX_DATA[1] ),   //                             .hps_io_emac1_inst_TXD1
        .hps_0_hps_io_hps_io_emac1_inst_TXD2   ( HPS_ENET_TX_DATA[2] ),   //                             .hps_io_emac1_inst_TXD2
        .hps_0_hps_io_hps_io_emac1_inst_TXD3   ( HPS_ENET_TX_DATA[3] ),   //                             .hps_io_emac1_inst_TXD3
        .hps_0_hps_io_hps_io_emac1_inst_RXD0   ( HPS_ENET_RX_DATA[0] ),   //                             .hps_io_emac1_inst_RXD0
        .hps_0_hps_io_hps_io_emac1_inst_MDIO   ( HPS_ENET_MDIO ),         //                             .hps_io_emac1_inst_MDIO
        .hps_0_hps_io_hps_io_emac1_inst_MDC    ( HPS_ENET_MDC  ),         //                             .hps_io_emac1_inst_MDC
        .hps_0_hps_io_hps_io_emac1_inst_RX_CTL ( HPS_ENET_RX_DV),         //                             .hps_io_emac1_inst_RX_CTL
        .hps_0_hps_io_hps_io_emac1_inst_TX_CTL ( HPS_ENET_TX_EN),         //                             .hps_io_emac1_inst_TX_CTL
        .hps_0_hps_io_hps_io_emac1_inst_RX_CLK ( HPS_ENET_RX_CLK),        //                             .hps_io_emac1_inst_RX_CLK
        .hps_0_hps_io_hps_io_emac1_inst_RXD1   ( HPS_ENET_RX_DATA[1] ),   //                             .hps_io_emac1_inst_RXD1
        .hps_0_hps_io_hps_io_emac1_inst_RXD2   ( HPS_ENET_RX_DATA[2] ),   //                             .hps_io_emac1_inst_RXD2
        .hps_0_hps_io_hps_io_emac1_inst_RXD3   ( HPS_ENET_RX_DATA[3] ),   //                             .hps_io_emac1_inst_RXD3		  
        //HPS SD card 
		  .hps_0_hps_io_hps_io_sdio_inst_CMD     ( HPS_SD_CMD    ),           //                               .hps_io_sdio_inst_CMD
        .hps_0_hps_io_hps_io_sdio_inst_D0      ( HPS_SD_DATA[0]     ),      //                               .hps_io_sdio_inst_D0
        .hps_0_hps_io_hps_io_sdio_inst_D1      ( HPS_SD_DATA[1]     ),      //                               .hps_io_sdio_inst_D1
        .hps_0_hps_io_hps_io_sdio_inst_CLK     ( HPS_SD_CLK   ),            //                               .hps_io_sdio_inst_CLK
        .hps_0_hps_io_hps_io_sdio_inst_D2      ( HPS_SD_DATA[2]     ),      //                               .hps_io_sdio_inst_D2
        .hps_0_hps_io_hps_io_sdio_inst_D3      ( HPS_SD_DATA[3]     ),      //                               .hps_io_sdio_inst_D3
        //HPS USB 		  
		  .hps_0_hps_io_hps_io_usb1_inst_D0      ( HPS_USB_DATA[0]    ),      //                               .hps_io_usb1_inst_D0
        .hps_0_hps_io_hps_io_usb1_inst_D1      ( HPS_USB_DATA[1]    ),      //                               .hps_io_usb1_inst_D1
        .hps_0_hps_io_hps_io_usb1_inst_D2      ( HPS_USB_DATA[2]    ),      //                               .hps_io_usb1_inst_D2
        .hps_0_hps_io_hps_io_usb1_inst_D3      ( HPS_USB_DATA[3]    ),      //                               .hps_io_usb1_inst_D3
        .hps_0_hps_io_hps_io_usb1_inst_D4      ( HPS_USB_DATA[4]    ),      //                               .hps_io_usb1_inst_D4
        .hps_0_hps_io_hps_io_usb1_inst_D5      ( HPS_USB_DATA[5]    ),      //                               .hps_io_usb1_inst_D5
        .hps_0_hps_io_hps_io_usb1_inst_D6      ( HPS_USB_DATA[6]    ),      //                               .hps_io_usb1_inst_D6
        .hps_0_hps_io_hps_io_usb1_inst_D7      ( HPS_USB_DATA[7]    ),      //                               .hps_io_usb1_inst_D7
        .hps_0_hps_io_hps_io_usb1_inst_CLK     ( HPS_USB_CLKOUT    ),       //                               .hps_io_usb1_inst_CLK
        .hps_0_hps_io_hps_io_usb1_inst_STP     ( HPS_USB_STP    ),          //                               .hps_io_usb1_inst_STP
        .hps_0_hps_io_hps_io_usb1_inst_DIR     ( HPS_USB_DIR    ),          //                               .hps_io_usb1_inst_DIR
        .hps_0_hps_io_hps_io_usb1_inst_NXT     ( HPS_USB_NXT    ),          //                               .hps_io_usb1_inst_NXT
			//HPS SPI 		  
		  .hps_0_hps_io_hps_io_spim1_inst_CLK    ( HPS_SPIM_CLK  ),           //                               .hps_io_spim1_inst_CLK
        .hps_0_hps_io_hps_io_spim1_inst_MOSI   ( HPS_SPIM_MOSI ),           //                               .hps_io_spim1_inst_MOSI
        .hps_0_hps_io_hps_io_spim1_inst_MISO   ( HPS_SPIM_MISO ),           //                               .hps_io_spim1_inst_MISO
        .hps_0_hps_io_hps_io_spim1_inst_SS0    ( HPS_SPIM_SS   ),             //                               .hps_io_spim1_inst_SS0
			//HPS UART		
		  .hps_0_hps_io_hps_io_uart0_inst_RX     ( HPS_UART_RX   ),          //                               .hps_io_uart0_inst_RX
        .hps_0_hps_io_hps_io_uart0_inst_TX     ( HPS_UART_TX   ),          //                               .hps_io_uart0_inst_TX
			//HPS I2C1
		  .hps_0_hps_io_hps_io_i2c0_inst_SDA     ( HPS_I2C0_SDAT  ),        //                               .hps_io_i2c0_inst_SDA
        .hps_0_hps_io_hps_io_i2c0_inst_SCL     ( HPS_I2C0_SCLK  ),        //                               .hps_io_i2c0_inst_SCL
			//HPS I2C2
		  .hps_0_hps_io_hps_io_i2c1_inst_SDA     ( HPS_I2C1_SDAT  ),        //                               .hps_io_i2c1_inst_SDA
        .hps_0_hps_io_hps_io_i2c1_inst_SCL     ( HPS_I2C1_SCLK  ),        //                               .hps_io_i2c1_inst_SCL
         //GPIO 
		  .hps_0_hps_io_hps_io_gpio_inst_GPIO09  ( HPS_CONV_USB_N ),  //                               .hps_io_gpio_inst_GPIO09
        .hps_0_hps_io_hps_io_gpio_inst_GPIO35  ( HPS_ENET_INT_N ),  //                               .hps_io_gpio_inst_GPIO35
        .hps_0_hps_io_hps_io_gpio_inst_GPIO40  ( HPS_LTC_GPIO   ),  //                               .hps_io_gpio_inst_GPIO40
        .hps_0_hps_io_hps_io_gpio_inst_GPIO53  ( HPS_LED   ),  //                               .hps_io_gpio_inst_GPIO53
        .hps_0_hps_io_hps_io_gpio_inst_GPIO54  ( HPS_KEY   ),  //                               .hps_io_gpio_inst_GPIO54
        .hps_0_hps_io_hps_io_gpio_inst_GPIO61  ( HPS_GSENSOR_INT ),  //                               .hps_io_gpio_inst_GPIO61
         //FPGA Partion
		  .led_pio_external_connection_export    ( LED[6:0] 	),    //    led_pio_external_connection.export
        .dipsw_pio_external_connection_export  ( SW	),  //  dipsw_pio_external_connection.export
        .button_pio_external_connection_export ( KEY	), // button_pio_external_connection.export
        .hps_0_h2f_reset_reset_n               (1'b1 ),                //                hps_0_h2f_reset.reset_n        .pwm0_conduit_end_writeresponsevalid_n  (<connected-to-pwm0_conduit_end_writeresponsevalid_n>),  //               pwm0_conduit_end.writeresponsevalid_n
        .pwm0_conduit_end_export  (pwm_raw[0]),
        .pwm1_conduit_end_export  (pwm_raw[1]),
        .pwm2_conduit_end_export  (pwm_raw[2]),
        .pwm3_conduit_end_export  (pwm_raw[3]),
        .pwm4_conduit_end_export  (pwm_raw[4]),
        .pwm5_conduit_end_export  (pwm_raw[5]),
        .pwm6_conduit_end_export  (pwm_raw[6]),
        .pwm7_conduit_end_export  (pwm_raw[7]),
        .pwm8_conduit_end_export  (pwm_raw[8]),
        .pwm9_conduit_end_export  (pwm_raw[9]),
        .pwm10_conduit_end_export (pwm_raw[10]),
        .pwm11_conduit_end_export (pwm_raw[11]),
        .pwm12_conduit_end_export (pwm_raw[12]),
        .pwm13_conduit_end_export (pwm_raw[13]),
        .pwm14_conduit_end_export (pwm_raw[14]),
        .pwm15_conduit_end_export (pwm_raw[15]),
        .pwm16_conduit_end_export (pwm_raw[16]),
        .pwm17_conduit_end_export (pwm_raw[17]),
        // S08
        .pwm18_conduit_end_export            (pwm_raw[18]),
        .pwm19_conduit_end_export            (pwm_raw[19]),
        .pio_lcd_external_connection_export  (pio_lcd_out),
        .pio_in_external_connection_export   ({2'b00, GPIO_0[9], GPIO_0[8]}),  // bit0 PIR, bit1 botão
        .spi_lcd_external_MISO               (GPIO_0[5]),
        .spi_lcd_external_MOSI               (lcd_mosi),
        .spi_lcd_external_SCLK               (lcd_sclk),
        .spi_lcd_external_SS_n               (lcd_ss_n),
        // S09
        .pio_cam_external_connection_export     (pio_cam_out),
        .pio_cam_in_external_connection_export  ({GPIO_0[13], GPIO_0[12], GPIO_0[10], GPIO_0[11]}), // HREF VSYNC SIOC SIOD
        .cam_capture_cam_pclk                   (GPIO_0[14]),
        .cam_capture_cam_href                   (GPIO_0[13]),
        .cam_capture_cam_vsync                  (GPIO_0[12]),
        .cam_capture_cam_d                      (GPIO_0[23:16]),
        // S11
        .medula_pwm_pwm_in                      (pwm_raw),
        .medula_pwm_pwm_out                     (pwm_safe)
	);

assign LED[7] = heart_beat[23];
reg [23:0] heart_beat;
always @ (posedge FPGA_CLK2_50)
begin
	heart_beat <= heart_beat + 1;
end


endmodule
