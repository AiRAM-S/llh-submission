`timescale 1ns / 1ps
`define  W_32         2'b00
`define  W_64         2'b01
`define  W_96         2'b10
`define  W_128        2'b11

module llh_round #(
    parameter W_MAX = 128,
    parameter ROWS  = 24
) (
    input  wire [1:0]               w_sel,
    input  wire [ROWS*W_MAX-1:0]    din_flat,
    input  wire [W_MAX-1:0]         rc,
    output wire [ROWS*W_MAX-1:0]    dout_flat
);

wire [W_MAX-1:0] din     [0:ROWS-1];
reg  [W_MAX-1:0] mixed   [0:ROWS-1];
wire [W_MAX-1:0] shifted [0:ROWS-1];
reg  [W_MAX-1:0] T       [0:35];

genvar g;
generate
    for (g = 0; g < ROWS; g = g + 1) begin : unpack
        assign din[g] = din_flat[g*W_MAX +: W_MAX];
        assign dout_flat[g*W_MAX +: W_MAX] =
            (g == ROWS-1) ? (shifted[g] ^ rc) : shifted[g];
    end
endgenerate

// Column 
always @(*) begin
    T[0]  = ~(din[0] ^ din[8] ^ (din[4] & din[12]));
    T[4]  = ~(din[4] ^ din[12] ^ (din[8] & din[16]));
    T[8]  = din[8] ^ din[16] ^ (din[12] & din[20]);
    T[12] = ~(din[12] ^ din[20] ^ (din[16] & din[0]));
    T[16] = ~(din[16] ^ din[0] ^ (din[20] & din[4]));
    T[20] = din[20] ^ din[4] ^ (din[0] & din[8]);

    T[1]  = ~(din[1] ^ din[9] ^ (din[5] & din[13]));
    T[5]  = ~(din[5] ^ din[13] ^ (din[9] & din[17]));
    T[9]  = din[9] ^ din[17] ^ (din[13] & din[21]);
    T[13] = ~(din[13] ^ din[21] ^ (din[17] & din[1]));
    T[17] = ~(din[17] ^ din[1] ^ (din[21] & din[5]));
    T[21] = din[21] ^ din[5] ^ (din[1] & din[9]);

    T[2]  = ~(din[2] ^ din[10] ^ (din[6] & din[14]));
    T[6]  = ~(din[6] ^ din[14] ^ (din[10] & din[18]));
    T[10] = din[10] ^ din[18] ^ (din[14] & din[22]);
    T[14] = ~(din[14] ^ din[22] ^ (din[18] & din[2]));
    T[18] = ~(din[18] ^ din[2] ^ (din[22] & din[6]));
    T[22] = din[22] ^ din[6] ^ (din[2] & din[10]);

    T[3]  = ~(din[3] ^ din[11] ^ (din[7] & din[15]));
    T[7]  = ~(din[7] ^ din[15] ^ (din[11] & din[19]));
    T[11] = din[11] ^ din[19] ^ (din[15] & din[23]);
    T[15] = ~(din[15] ^ din[23] ^ (din[19] & din[3]));
    T[19] = ~(din[19] ^ din[3] ^ (din[23] & din[7]));
    T[23] = din[23] ^ din[7] ^ (din[3] & din[11]);

    T[24] = T[4] ^ T[9];   T[25] = T[18] ^ T[23];
    mixed[0] = T[25] ^ T[9];  mixed[1] = T[25] ^ T[4];
    mixed[2] = T[24] ^ T[23]; mixed[3] = T[24] ^ T[18];

    T[26] = T[8] ^ T[1];   T[27] = T[22] ^ T[15];
    mixed[4] = T[27] ^ T[1];  mixed[5] = T[27] ^ T[8];
    mixed[6] = T[26] ^ T[15]; mixed[7] = T[26] ^ T[22];

    T[28] = T[12] ^ T[17]; T[29] = T[6] ^ T[3];
    mixed[8] = T[29] ^ T[17]; mixed[9] = T[29] ^ T[12];
    mixed[10]= T[28] ^ T[3];  mixed[11]= T[28] ^ T[6];

    T[30] = T[20] ^ T[5];  T[31] = T[10] ^ T[19];
    mixed[12]= T[31] ^ T[5];  mixed[13]= T[31] ^ T[20];
    mixed[14]= T[30] ^ T[19]; mixed[15]= T[30] ^ T[10];

    T[32] = T[0] ^ T[21];  T[33] = T[14] ^ T[11];
    mixed[16]= T[33] ^ T[21]; mixed[17]= T[33] ^ T[0];
    mixed[18]= T[32] ^ T[11]; mixed[19]= T[32] ^ T[14];

    T[34] = T[16] ^ T[13]; T[35] = T[2] ^ T[7];
    mixed[20]= T[35] ^ T[13]; mixed[21]= T[35] ^ T[16];
    mixed[22]= T[34] ^ T[7];  mixed[23]= T[34] ^ T[2];
end

barrel_shifter #(.S32(3),  .S64(2),  .S96(2),  .S128(1)) u_shift0  (.w_sel(w_sel), .din(mixed[0]),  .shift_num(7'd0), .dout(shifted[0]));
barrel_shifter #(.S32(16), .S64(25), .S96(11), .S128(16)) u_shift1  (.w_sel(w_sel), .din(mixed[1]),  .shift_num(7'd0), .dout(shifted[1]));
barrel_shifter #(.S32(13), .S64(20), .S96(28), .S128(55)) u_shift2  (.w_sel(w_sel), .din(mixed[2]),  .shift_num(7'd0), .dout(shifted[2]));
barrel_shifter #(.S32(26), .S64(51), .S96(53), .S128(118)) u_shift3 (.w_sel(w_sel), .din(mixed[3]),  .shift_num(7'd0), .dout(shifted[3]));
barrel_shifter #(.S32(8),  .S64(15), .S96(19), .S128(10)) u_shift4  (.w_sel(w_sel), .din(mixed[4]),  .shift_num(7'd0), .dout(shifted[4]));
barrel_shifter #(.S32(29), .S64(40), .S96(34), .S128(29)) u_shift5  (.w_sel(w_sel), .din(mixed[5]),  .shift_num(7'd0), .dout(shifted[5]));
barrel_shifter #(.S32(2),  .S64(37), .S96(57), .S128(72)) u_shift6  (.w_sel(w_sel), .din(mixed[6]),  .shift_num(7'd0), .dout(shifted[6]));
barrel_shifter #(.S32(23), .S64(6),  .S96(88), .S128(11)) u_shift7  (.w_sel(w_sel), .din(mixed[7]),  .shift_num(7'd0), .dout(shifted[7]));
barrel_shifter #(.S32(21), .S64(36), .S96(52), .S128(35)) u_shift8  (.w_sel(w_sel), .din(mixed[8]),  .shift_num(7'd0), .dout(shifted[8]));
barrel_shifter #(.S32(18), .S64(63), .S96(73), .S128(58)) u_shift9  (.w_sel(w_sel), .din(mixed[9]),  .shift_num(7'd0), .dout(shifted[9]));
barrel_shifter #(.S32(31), .S64(62), .S96(6),  .S128(105)) u_shift10 (.w_sel(w_sel), .din(mixed[10]), .shift_num(7'd0), .dout(shifted[10]));
barrel_shifter #(.S32(28), .S64(33), .S96(43), .S128(48)) u_shift11 (.w_sel(w_sel), .din(mixed[11]), .shift_num(7'd0), .dout(shifted[11]));
barrel_shifter #(.S32(10), .S64(1),  .S96(5),  .S128(76)) u_shift12 (.w_sel(w_sel), .din(mixed[12]), .shift_num(7'd0), .dout(shifted[12]));
barrel_shifter #(.S32(15), .S64(30), .S96(32), .S128(103)) u_shift13 (.w_sel(w_sel), .din(mixed[13]), .shift_num(7'd0), .dout(shifted[13]));
barrel_shifter #(.S32(4),  .S64(31), .S96(67), .S128(26)) u_shift14 (.w_sel(w_sel), .din(mixed[14]), .shift_num(7'd0), .dout(shifted[14]));
barrel_shifter #(.S32(9),  .S64(4),  .S96(14), .S128(101)) u_shift15 (.w_sel(w_sel), .din(mixed[15]), .shift_num(7'd0), .dout(shifted[15]));
barrel_shifter #(.S32(7),  .S64(38), .S96(70), .S128(5)) u_shift16  (.w_sel(w_sel), .din(mixed[16]), .shift_num(7'd0), .dout(shifted[16]));
barrel_shifter #(.S32(20), .S64(5),  .S96(7),  .S128(36)) u_shift17  (.w_sel(w_sel), .din(mixed[17]), .shift_num(7'd0), .dout(shifted[17]));
barrel_shifter #(.S32(17), .S64(8),  .S96(48), .S128(91)) u_shift18  (.w_sel(w_sel), .din(mixed[18]), .shift_num(7'd0), .dout(shifted[18]));
barrel_shifter #(.S32(30), .S64(47), .S96(1),  .S128(42)) u_shift19  (.w_sel(w_sel), .din(mixed[19]), .shift_num(7'd0), .dout(shifted[19]));
barrel_shifter #(.S32(12), .S64(19), .S96(55), .S128(78)) u_shift20  (.w_sel(w_sel), .din(mixed[20]), .shift_num(7'd0), .dout(shifted[20]));
barrel_shifter #(.S32(1),  .S64(52), .S96(94), .S128(113)) u_shift21 (.w_sel(w_sel), .din(mixed[21]), .shift_num(7'd0), .dout(shifted[21]));
barrel_shifter #(.S32(6),  .S64(57), .S96(45), .S128(44)) u_shift22 (.w_sel(w_sel), .din(mixed[22]), .shift_num(7'd0), .dout(shifted[22]));
barrel_shifter #(.S32(27), .S64(34), .S96(4),  .S128(127)) u_shift23 (.w_sel(w_sel), .din(mixed[23]), .shift_num(7'd0), .dout(shifted[23]));

endmodule
