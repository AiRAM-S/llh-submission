`timescale 1ns / 1ps
`define  W_32         2'b00
`define  W_64         2'b01
`define  W_96         2'b10
`define  W_128        2'b11
module barrel_shifter #(
    parameter W_MAX = 128,
    parameter integer S32  = 0,
    parameter integer S64  = 0,
    parameter integer S96  = 0,
    parameter integer S128 = 0
) (
    input  wire [1:0]           w_sel,
    input  wire [W_MAX-1:0]     din,
    output reg  [W_MAX-1:0]     dout
);

always @(*) begin
    case (w_sel)
        `W_32:  dout = {din[31:0], din[31:0]} >> (6'd32 - S32[5:0]);
        `W_64:  dout = {din[63:0], din[63:0]} >> (7'd64 - S64[6:0]);
        `W_96:  dout = {din[127:96],
                        (din[95:0] << S96[6:0]) |
                        (din[95:0] >> (7'd96 - S96[6:0]))};
        default:dout = (din << S128[6:0]) |
                       (din >> (8'd128 - {1'b0, S128[6:0]}));
    endcase
end

endmodule
