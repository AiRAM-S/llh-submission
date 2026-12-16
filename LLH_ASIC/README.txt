LLH算法ASIC实现自评估测试提交内容说明

本目录包含API_CryptHash文件夹和build文件夹，其中
API_CryptHash文件夹中包含verilog源码及测试向量，build文件夹
中包含log、网表及报告文件等。
上述目录结构符合《新一代商用密码算法ASIC实现自评估指引》中的
结构要求。

具体目录结构如下：
├── 低延迟杂凑算法LLH ASIC设计说明.docx
├── API_CryptHash
│   ├── Constraints
│   │   └── hash_algorithm.sdc
│   ├── Implementations
│   │   ├── Basic_Implementation
│   │   │   ├── llh_axi.v
│   │   │   ├── llh_core.v
│   │   │   ├── llh_padding.v
│   │   │   ├── llh_rc.v
│   │   │   ├── llh_shift.v
│   │   │   └── llh_top.v
│   │   ├── HighPerformance_Implementation
│   │   │   ├── llh_axi.v
│   │   │   ├── llh_core.v
│   │   │   ├── llh_padding.v
│   │   │   ├── llh_rc.v
│   │   │   ├── llh_round.v
│   │   │   ├── llh_shift.v
│   │   │   └── llh_top.v
│   │   └── LowSize_Implementation
│   │       ├── llh_axi.v
│   │       ├── llh_core.v
│   │       ├── llh_padding.v
│   │       ├── llh_rc.v
│   │       ├── llh_shift.v
│   │       └── llh_top.v
│   ├── Normalized
│   │   ├── normalize.py
│   │   ├── norm_calc.tcl
│   │   └── norm_param.txt
│   ├── Scripts
│   │   └── run_dc.tcl
│   └── Test_Vector
│       ├── KAT_Incremental.txt
│       ├── KAT_LongMsg.txt
│       └── KAT_ShortMsg.txt
├── build
│   ├── log
│   │   └── result_293_1794_5986_7874_22089_0197_28389_9990.log
│   ├── netlist
│   │   ├── hash_top_HighPerformance.v
│   │   └── hash_top_LowSize.v
│   ├── report
│   │   ├── dc
│   │   │   ├── hash_top_Basic.qor
│   │   │   ├── hash_top_HighPerformance.qor
│   │   │   └── hash_top_LowSize.qor
│   │   └── normalized
│   │       ├── 归一化指标计算报告-性能优化版.docx
│   │       └── 归一化指标计算报告-资源优化版.docx
│   └── result
│       ├── 低延迟杂凑算法LLH自评估测试报告-参考实现版.docx
│       ├── 低延迟杂凑算法LLH自评估测试报告-性能优化版.docx
│       ├── 低延迟杂凑算法LLH自评估测试报告-资源优化版.docx
│       └── 附件一_测试数据.txt
└── README.txt

优化手段：1.性能优化：通过并联4个轮运算，实现1个周期运算4轮
          2.面积资源优化：多轮复用一套轮运算，移位值常数化
复现步骤：1）功能测试：
a．vcs -debug_all -full64 -l comp.log -debug_access +mda -sverilog -timescale=1ns/1ps -f file.f
b．./simv
2）面积测试：见API_CryptHash/ Scripts/run_dc.tcl
3）功耗测试：pa_shell -tcl run.tcl
4）归一化计算：tclsh run_normalize.tcl

2026.11.30 update rtl 
   1. 修改丢弃最后一个不足一个块的短数据的错误。
   2. 更新性能优化版和资源优化版代码。

2026.12.15 update rtl
   1.修改总线写入和读出均为小端序，并硬件处理末字节排序。
   2.更新测试数据
   3.更新综合报告、归一化指标计算报告、自评估测试报告。
