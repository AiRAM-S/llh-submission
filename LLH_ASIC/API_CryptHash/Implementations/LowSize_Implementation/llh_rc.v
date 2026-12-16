`timescale 1ns / 1ps
`define  MAX_W        128
`define  W_32         2'b00
`define  W_64         2'b01
`define  W_96         2'b10
`define  W_128        2'b11
module const_rom #(
    parameter SIGMA_W = 7,
    parameter RC_W    = 128,
    parameter SIGMA_D = 24,
    parameter MAX_RC  = 40
) (
    input  wire [1:0]        w_sel,
    input  wire [5:0]        round_cnt,
    output reg [RC_W-1:0]    rc
);

    wire [31:0] rc_word [0:159];
    assign rc_word[0] = 32'hB7E15162;
    assign rc_word[1] = 32'h8AED2A6A;
    assign rc_word[2] = 32'hBF715880;
    assign rc_word[3] = 32'h9CF4F3C7;
    assign rc_word[4] = 32'h62E7160F;
    assign rc_word[5] = 32'h38B4DA56;
    assign rc_word[6] = 32'hA784D904;
    assign rc_word[7] = 32'h5190CFEF;
    assign rc_word[8] = 32'h324E7738;
    assign rc_word[9] = 32'h926CFBE5;
    assign rc_word[10] = 32'hF4BF8D8D;
    assign rc_word[11] = 32'h8C31D763;
    assign rc_word[12] = 32'hDA06C80A;
    assign rc_word[13] = 32'hBB1185EB;
    assign rc_word[14] = 32'h4F7C7B57;
    assign rc_word[15] = 32'h57F59584;
    assign rc_word[16] = 32'h90CFD47D;
    assign rc_word[17] = 32'h7C19BB42;
    assign rc_word[18] = 32'h158D9554;
    assign rc_word[19] = 32'hF7B46BCE;
    assign rc_word[20] = 32'hD55C4D79;
    assign rc_word[21] = 32'hFD5F24D6;
    assign rc_word[22] = 32'h613C31C3;
    assign rc_word[23] = 32'h839A2DDF;
    assign rc_word[24] = 32'h8A9A276B;
    assign rc_word[25] = 32'hCFBFA1C8;
    assign rc_word[26] = 32'h77C56284;
    assign rc_word[27] = 32'hDAB79CD4;
    assign rc_word[28] = 32'hC2B3293D;
    assign rc_word[29] = 32'h20E9E5EA;
    assign rc_word[30] = 32'hF02AC60A;
    assign rc_word[31] = 32'hCC93ED87;
    assign rc_word[32] = 32'h4422A52E;
    assign rc_word[33] = 32'hCB238FEE;
    assign rc_word[34] = 32'hE5AB6ADD;
    assign rc_word[35] = 32'h835FD1A0;
    assign rc_word[36] = 32'h753D0A8F;
    assign rc_word[37] = 32'h78E537D2;
    assign rc_word[38] = 32'hB95BB79D;
    assign rc_word[39] = 32'h8DCAEC64;
    assign rc_word[40] = 32'h2C1E9F23;
    assign rc_word[41] = 32'hB829B5C2;
    assign rc_word[42] = 32'h780BF387;
    assign rc_word[43] = 32'h37DF8BB3;
    assign rc_word[44] = 32'h00D01334;
    assign rc_word[45] = 32'hA0D0BD86;
    assign rc_word[46] = 32'h45CBFA73;
    assign rc_word[47] = 32'hA6160FFE;
    assign rc_word[48] = 32'h393C48CB;
    assign rc_word[49] = 32'hBBCA060F;
    assign rc_word[50] = 32'h0FF8EC6D;
    assign rc_word[51] = 32'h31BEB5CC;
    assign rc_word[52] = 32'hEED7F2F0;
    assign rc_word[53] = 32'hBB088017;
    assign rc_word[54] = 32'h163BC60D;
    assign rc_word[55] = 32'hF45A0ECB;
    assign rc_word[56] = 32'h1BCD289B;
    assign rc_word[57] = 32'h06CBBFEA;
    assign rc_word[58] = 32'h21AD08E1;
    assign rc_word[59] = 32'h847F3F73;
    assign rc_word[60] = 32'h78D56CED;
    assign rc_word[61] = 32'h94640D6E;
    assign rc_word[62] = 32'hF0D3D37B;
    assign rc_word[63] = 32'hE67008E1;
    assign rc_word[64] = 32'h86D1BF27;
    assign rc_word[65] = 32'h5B9B241D;
    assign rc_word[66] = 32'hEB64749A;
    assign rc_word[67] = 32'h47DFDFB9;
    assign rc_word[68] = 32'h6632C3EB;
    assign rc_word[69] = 32'h061B6472;
    assign rc_word[70] = 32'hBBF84C26;
    assign rc_word[71] = 32'h144E49C2;
    assign rc_word[72] = 32'hD04C324E;
    assign rc_word[73] = 32'hF10DE513;
    assign rc_word[74] = 32'hD3F5114B;
    assign rc_word[75] = 32'h8B5D374D;
    assign rc_word[76] = 32'h93CB8879;
    assign rc_word[77] = 32'hC7D52FFD;
    assign rc_word[78] = 32'h72BA0AAE;
    assign rc_word[79] = 32'h7277DA7B;
    assign rc_word[80] = 32'hA1B4AF14;
    assign rc_word[81] = 32'h88D8E836;
    assign rc_word[82] = 32'hAF14865E;
    assign rc_word[83] = 32'h6C37AB68;
    assign rc_word[84] = 32'h76FE690B;
    assign rc_word[85] = 32'h57112138;
    assign rc_word[86] = 32'h2AF341AF;
    assign rc_word[87] = 32'hE94F77BC;
    assign rc_word[88] = 32'hF06C83B8;
    assign rc_word[89] = 32'hFF5675F0;
    assign rc_word[90] = 32'h979074AD;
    assign rc_word[91] = 32'h9A787BC5;
    assign rc_word[92] = 32'hB9BD4B0C;
    assign rc_word[93] = 32'h5937D3ED;
    assign rc_word[94] = 32'hE4C3A793;
    assign rc_word[95] = 32'h96215EDA;
    assign rc_word[96] = 32'hB1F57D0B;
    assign rc_word[97] = 32'h5A7DB461;
    assign rc_word[98] = 32'hDD8F3C75;
    assign rc_word[99] = 32'h540D0012;
    assign rc_word[100] = 32'h1FD56E95;
    assign rc_word[101] = 32'hF8C731E9;
    assign rc_word[102] = 32'hC4D7221B;
    assign rc_word[103] = 32'hBED0C62B;
    assign rc_word[104] = 32'hB5A87804;
    assign rc_word[105] = 32'hB679A0CA;
    assign rc_word[106] = 32'hA41D802A;
    assign rc_word[107] = 32'h4604C311;
    assign rc_word[108] = 32'hB71DE3E5;
    assign rc_word[109] = 32'hC6B400E0;
    assign rc_word[110] = 32'h24A6668C;
    assign rc_word[111] = 32'hCF2E2DE8;
    assign rc_word[112] = 32'h6876E4F5;
    assign rc_word[113] = 32'hC50000F0;
    assign rc_word[114] = 32'hA93B3AA7;
    assign rc_word[115] = 32'hE6342B30;
    assign rc_word[116] = 32'h2A0A4737;
    assign rc_word[117] = 32'h3B25F73E;
    assign rc_word[118] = 32'h3B26D569;
    assign rc_word[119] = 32'hFE2291AD;
    assign rc_word[120] = 32'h36D6A147;
    assign rc_word[121] = 32'hD1060B87;
    assign rc_word[122] = 32'h1A2801F9;
    assign rc_word[123] = 32'h78376408;
    assign rc_word[124] = 32'h2FF592D9;
    assign rc_word[125] = 32'h140DB1E9;
    assign rc_word[126] = 32'h399DF4B0;
    assign rc_word[127] = 32'hE14CA8E8;
    assign rc_word[128] = 32'h8EE9110B;
    assign rc_word[129] = 32'h2BD4FA98;
    assign rc_word[130] = 32'hEED150CA;
    assign rc_word[131] = 32'h6DD89322;
    assign rc_word[132] = 32'h45EF7592;
    assign rc_word[133] = 32'hC703F532;
    assign rc_word[134] = 32'hCE3A30CD;
    assign rc_word[135] = 32'h31C070EB;
    assign rc_word[136] = 32'h36B4195F;
    assign rc_word[137] = 32'hF33FB1C6;
    assign rc_word[138] = 32'h6C7D70F9;
    assign rc_word[139] = 32'h3918107C;
    assign rc_word[140] = 32'hE2051FED;
    assign rc_word[141] = 32'h33F6D1DE;
    assign rc_word[142] = 32'h9491C7DE;
    assign rc_word[143] = 32'hA6A5A442;
    assign rc_word[144] = 32'hE154C8BB;
    assign rc_word[145] = 32'h6D8D0362;
    assign rc_word[146] = 32'h803BC248;
    assign rc_word[147] = 32'hD414478C;
    assign rc_word[148] = 32'h2AFB07FF;
    assign rc_word[149] = 32'hE78E89B9;
    assign rc_word[150] = 32'hFECA7E30;
    assign rc_word[151] = 32'h60C08F0D;
    assign rc_word[152] = 32'h61F8E368;
    assign rc_word[153] = 32'h01DF66D1;
    assign rc_word[154] = 32'hD8F9392E;
    assign rc_word[155] = 32'h52CAEF06;
    assign rc_word[156] = 32'h53199479;
    assign rc_word[157] = 32'hDF2BE64B;
    assign rc_word[158] = 32'hBAAB008C;
    assign rc_word[159] = 32'hA8A06FDA;

    wire [6:0] n32 = {1'b0, round_cnt};
    wire [6:0] n64 = {1'b0, round_cnt, 1'b0};
    wire [7:0] n96 = {3'b0, round_cnt, 1'b0} + {2'b0, round_cnt};
    wire [7:0] n128 = {2'b0, round_cnt, 2'b0};
    always @(*) begin
        case (w_sel)
            `W_32:  rc = {96'd0, rc_word[n32]};
            `W_64:  rc = {64'd0, rc_word[n64], rc_word[n64+1'b1]};
            `W_96:  rc = {32'd0, rc_word[n96], rc_word[n96+1'b1], rc_word[n96+2'd2]};
            default: rc = {rc_word[n128], rc_word[n128+1'b1],
                           rc_word[n128+2'd2], rc_word[n128+2'd2+1'b1]};
        endcase
    end
endmodule
