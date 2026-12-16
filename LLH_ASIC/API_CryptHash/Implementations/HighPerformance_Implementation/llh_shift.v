`timescale 1ns / 1ps
`define  MAX_W        128      // 最大字宽（硬件固定128bit，动态适配小位宽）
`define  ROWS         24       // 固定行数
`define  RATE_ROWS    4        // 固定Rate行数
`define  CAP_ROWS     20       // 固定Cap行数
`define  MAX_NR       40       // 最大轮数（W=128时40轮）
`define  AXI_DATA_W   128       // AXI-Lite数据位宽
`define  AXI_ADDR_W   32        // AXI-Lite地址位宽

`define  W_32         2'b00
`define  W_64         2'b01
`define  W_96         2'b10
`define  W_128        2'b11
module barrel_shifter #(
    parameter W_MAX = `MAX_W,
    parameter integer S32  = -1,
    parameter integer S64  = -1,
    parameter integer S96  = -1,
    parameter integer S128 = -1
) (
    input  wire [1:0]           w_sel,      // W配置
    input  wire [W_MAX-1:0]     din,        // 输入数据
    input  wire [6:0]           shift_num,  // 移位位数(0~127)
    output reg  [W_MAX-1:0]     dout        // 循环左移输出
);

wire [6:0] s32  = (S32  >= 0) ? S32  : shift_num;
wire [6:0] s64  = (S64  >= 0) ? S64  : shift_num;
wire [6:0] s96  = (S96  >= 0) ? S96  : shift_num;
wire [6:0] s128 = (S128 >= 0) ? S128 : shift_num;

always @(*) begin
    case(w_sel)
        `W_32:  dout = {96'd0, (din[31:0] << s32) | (din[31:0] >> (6'd32 - s32))};
        `W_64:  dout = {64'd0, (din[63:0] << s64) | (din[63:0] >> (7'd64 - s64))};
        `W_96:  dout = {32'd0, (din[95:0] << s96) | (din[95:0] >> (7'd96 - s96))};
        default:dout = (din << s128) | (din >> (8'd128 - s128));
    endcase
end

endmodule
