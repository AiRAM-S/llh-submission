`timescale 1ns / 1ps
module msg_padder #(
    parameter MAX_BYTES = 128,
    parameter DATA_W    = 32
) (
    input  wire               clk,
    input  wire               rst_n,

    input  wire [1:0]         w_sel,          // 当前W配置
    input  wire [127:0]       wdata,
    output reg                wready,
    input  wire               msg_valid,
    input       [63:0]        len,

    input  wire               start,

    output reg                out_valid,
    input  wire               out_ready,
    output reg [MAX_BYTES*8-1:0] buf_data,

    output                    idle,
    output                    busy,
    output reg                last_group
);

localparam IDLE      = 2'd0,
           PADDING   = 2'd1,  //padding and send the remain bits
           SEND      = 2'd2,
           DONE      = 2'd3;

wire [3:0]     recv_times;
wire [63:0]    data_group;
wire [10:0]    data_bits;
wire           send_state_done;
reg  [63:0]    group;
reg  [3:0]     recv_cnt;
wire [1023:0]  msg_pad;
wire [127:0]   wdata_be = {wdata[7:0],wdata[15:8],wdata[23:16],wdata[31:24],
                           wdata[39:32],wdata[47:40],wdata[55:48],wdata[63:56],
                           wdata[71:64],wdata[79:72],wdata[87:80],wdata[95:88],
                           wdata[103:96],wdata[111:104],wdata[119:112],wdata[127:120]};
reg  [10:0]    remain_data;
reg  [1:0]     state, next_state;
reg            padding_flag;


// one r_bits need receive 2/4/6/8 times 128bits wdate  
assign recv_times = (w_sel == 2'b00) ? 4'd2 :
                    (w_sel == 2'b01) ? 4'd4 :
                    (w_sel == 2'b10) ? 4'd6 :
                                       4'd8;
// 768 = 3 * 256.  256 == 1 (mod 3).
// len / 768 = q / 3
wire [10:0] len_byte_sum;
wire [1:0]  len_byte_sum_mod3;
assign len_byte_sum = len[15:8]  + len[23:16] + len[31:24] + len[39:32] +
                      len[47:40] + len[55:48] + len[63:56];
assign len_byte_sum_mod3 = len_byte_sum % 11'd3;

assign data_group = (w_sel == 2'b00) ? (len >> 8)  :
                    (w_sel == 2'b01) ? (len >> 9)  :
                    (w_sel == 2'b10) ? ((len >> 8) / 64'd3) :
                                       (len >> 10);
assign data_bits  = (w_sel == 2'b00) ? {3'd0, len[7:0]} :
                    (w_sel == 2'b01) ? {2'd0, len[8:0]} :
                    (w_sel == 2'b10) ? ({1'b0, len_byte_sum_mod3, 8'd0} +
                                        {3'd0, len[7:0]}) :
                                       {1'b0, len[9:0]};
//data group already sent, remain bits need padding
assign send_state_done = (group == data_group) && |data_bits;

always @(posedge clk ) begin
    if (!rst_n) begin
        state <= IDLE;
    end else begin
        state <= next_state;
    end
end
always @(*) begin
    case (state)
        IDLE: begin
            if (start && group < data_group) begin
                next_state = SEND;
            end
            else if(start && ((group == data_group && |data_bits) | len == 64'd0))begin
                next_state = PADDING;
            end
            else  begin
                next_state = IDLE;
            end
        end
        // send group data to llh core when (L mod r =0)
        SEND: begin
            if(send_state_done)begin
                next_state = PADDING;
            end
            else if(group == data_group && ~(&data_bits))begin
                 next_state = DONE;
            end
            else begin
                 next_state = SEND;
            end
        end
        //padding the remain data and send to llh core        
        PADDING: begin
            if(remain_data >= data_bits)begin
                next_state = DONE;
            end
            else begin
                next_state = PADDING;
            end
        end
        DONE: begin
            next_state = DONE;
        end
        default: next_state = IDLE;
    endcase
end
assign  busy = (state != IDLE);
assign  idle = (state == IDLE);
always @(posedge clk ) begin
    if (!rst_n) begin
        out_valid   <= 1'b0;
        wready      <= 1'd0;
        recv_cnt    <= 4'd0;
        group       <= 64'd0;
        remain_data <= 11'd0;
        last_group  <= 1'd0;
        padding_flag <= 1'd0;
    end else begin
        case (state)
            IDLE: begin
                out_valid <= 1'b0;
            end
            SEND: begin
                if(recv_cnt != recv_times && out_valid == 1'd0 && wready == 1'd0)begin
                    wready <= 1'd1;
                end
                else if(msg_valid == 1'b1)begin
                    wready <= 1'd0;
                end
                //receive 128 bits data
                if(msg_valid && wready && ~out_valid)begin
                    recv_cnt <= recv_cnt + 4'd1;
                end
                else if(recv_cnt == recv_times)begin
                    recv_cnt <= 4'd0;
                end
                //update data group already sent
                if(out_valid && out_ready)begin
                    group <= group + 64'd1;
                end
                else if(group == data_group)begin
                    group <= 64'd0;
                end
                if(recv_cnt == recv_times)begin
                    out_valid <= 1'b1;
                end
                else if(out_ready) begin
                    out_valid <= 1'b0;
                end
                if((group == data_group - 1'b1) && (data_bits == 11'd0) &&
                   (recv_cnt == recv_times))begin
                    last_group <= 1'd1;
                end
            end
            PADDING: begin
                padding_flag <= 1'd1;
                if(remain_data < data_bits && wready == 1'd0)begin
                    wready <= 1'd1;
                end
                else if(msg_valid == 1'b1)begin
                    wready <= 1'd0;
                end
                if(msg_valid && wready)begin
                    remain_data <= remain_data + 11'd128;
                end
                else if(remain_data >= data_bits)begin
                    remain_data <= 11'd0;
                end
                if(remain_data >= data_bits)begin
                    out_valid  <= 1'b1;
                    last_group <= 1'd1;
                end
                else if(out_ready) begin
                    out_valid <= 1'b0;
                end
            end
            DONE: begin
                if(out_ready) begin
                    out_valid <= 1'b0;
                end
            end
            default: ;
        endcase
    end
end

always @(posedge clk ) begin
    if (!rst_n) begin
        buf_data <= 1024'd0;
    end else begin
        case (state)
            SEND: begin
                if(msg_valid && wready)begin
                    case(w_sel)
                      2'b00: buf_data <= {buf_data[895:768], wdata_be,{768{1'b0}}};
                      2'b01: buf_data <= {buf_data[895:512], wdata_be,{512{1'b0}}};
                      2'b10: buf_data <= {buf_data[895:256], wdata_be,{256{1'b0}}};
                      2'b11: buf_data <= {buf_data[895:0],   wdata_be};
                      default: ;
                    endcase
                end
                else if(group == data_group) begin
                    buf_data <= 1024'd0;
                end
            end
            PADDING: begin
                if(msg_valid && wready)begin
                    case(remain_data[9:7])
                      3'd0: buf_data <= {wdata_be, {896{1'b0}}};
                      3'd1: buf_data <= {buf_data[1023:896], wdata_be, {768{1'b0}}};
                      3'd2: buf_data <= {buf_data[1023:768], wdata_be, {640{1'b0}}};
                      3'd3: buf_data <= {buf_data[1023:640], wdata_be, {512{1'b0}}};
                      3'd4: buf_data <= {buf_data[1023:512], wdata_be, {384{1'b0}}};
                      3'd5: buf_data <= {buf_data[1023:384], wdata_be, {256{1'b0}}};
                      3'd6: buf_data <= {buf_data[1023:256], wdata_be, {128{1'b0}}};
                      3'd7: buf_data <= {buf_data[1023:128], wdata_be};
                      default: ;
                    endcase
                end
            end
            DONE: begin
                if(padding_flag)begin
                    buf_data <= msg_pad;
                end
            end
            default: ;
        endcase
    end
end
wire [1023:0] valid_mask;

msg_mask1024 u_msg_mask (
    .data_bits(data_bits),
    .mask(valid_mask)
);

assign msg_pad = (data_bits == 11'd0) ? 1024'd0 :
                 ((buf_data & valid_mask) | ~valid_mask);
endmodule

module msg_mask1024 (
    input  wire [10:0]   data_bits,
    output wire [1023:0] mask
);
assign mask = (data_bits == 11'd0) ? 1024'd0 :
                  ~({1024{1'b1}} >> data_bits);

endmodule
