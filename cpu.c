#include "cpu_common.h"

void fetch(CPU *cpu)
{
    uint8_t byte0 = read_mem(cpu, cpu->pc, 1);//内存读首字节
    if (cpu->stat != AOK) {
        return;  // 访存越界返0 = halt机器码
    }
    cpu->icode = byte0 >> 4; //指令码
    cpu->ifun = byte0 & 0xF; //功能码

    /* TODO: 校验指令和寄存器编码，处理 halt，读取寄存器字节和立即数，计算 valP。
       完成实现后删除下面的占位状态。 */

    //  12 个 icode 
    // 普通指令:ifun=0，OPq：addq/subq/andq/xorq，条件指令：rrmovq/jXX -7种条件
    int max_ifun = 0;
    if (cpu->icode == I_ALU) {
        max_ifun = 3;
    } else if (cpu->icode == I_RRMOVQ || cpu->icode == I_JMP) {
        max_ifun = 6;
    }
    // 先校验再halt eg：0x01 先halt当停机处理
    if (cpu->icode > I_POPQ || cpu->ifun > max_ifun) {
        cpu->stat = INS;
        return;
    }
    if (cpu->icode == I_HALT) {
        cpu->stat = HLT;
        return;
    }


    // 格式：指令字节、是否有寄存器字节、是否有8字节valC
    const int has_reg_and_valC = cpu->icode == I_IRMOVQ || cpu->icode == I_RMMOVQ || cpu->icode == I_MRMOVQ;
    // pushq 和 popq 两字节:第二字节的高四位指定 rA，低四位 F 占位符
    const int reg_only = cpu->icode == I_ALU || cpu->icode == I_RRMOVQ ||
                         cpu->icode == I_PUSHQ || cpu->icode == I_POPQ;//2B
    if (has_reg_and_valC || reg_only) { //校验寄存器字节
        uint8_t byte1 = read_mem(cpu, cpu->pc + 1, 1);
        if (cpu->stat != AOK) {
            return;
        }
        cpu->rA = byte1 >> 4;
        cpu->rB = byte1 & 0xF;

        //校验非法寄存器
        int regs_ok;
        if (cpu->icode == I_IRMOVQ) {
            regs_ok = cpu->rA == RNONE && cpu->rB < RNONE; //ra占位
        } else if (cpu->icode == I_PUSHQ || cpu->icode == I_POPQ) { 
            regs_ok = cpu->rA < RNONE && cpu->rB == RNONE;//显式指定一个寄存器，rb占位
        } else {
            regs_ok = cpu->rA < RNONE && cpu->rB < RNONE; //均真
        }
        if (!regs_ok) {
            cpu->stat = INS;
            return;
        }
    }

    if (has_reg_and_valC || cpu->icode == I_JMP || cpu->icode == I_CALL) {
        // 这两个从 PC+1 读目标地址
        // 带寄存器字节的指令从 PC+2 读常数
        const uint64_t valC_addr = cpu->pc + (has_reg_and_valC ? 2 : 1); //有无寄存器字节：前-irmovq、mrmovq、rmmovq，后jmp、call
        cpu->valC = read_mem(cpu, valC_addr, 8);  //irmovq 的 valC_addr：pc+2，反之pc+1，开始读8B
        cpu->valP = valC_addr + 8; //下一条指令地址
    } else if (reg_only) { //2字节指令，没有立即数
        cpu->valP = cpu->pc + 2;
    } else if (cpu->icode == I_NOP || cpu->icode == I_RET) { //1字节指令
        // ret返回地址由访存阶段从栈顶读出
        cpu->valP = cpu->pc + 1;
    }
}

// 从reg读源操作数，写入vala和b
void decode(CPU *cpu)
{
    /* TODO: 根据指令选择源寄存器，将读取的值写入 valA 和 valB。
       栈操作隐式使用 RSP，RNONE 对应的值为 0。 */

    //vala
    if (cpu->icode == I_ALU || cpu->icode == I_RRMOVQ ||
        cpu->icode == I_RMMOVQ || cpu->icode == I_PUSHQ) {//显式源寄存器
        cpu->valA = cpu->reg[cpu->rA];//操作数、源、写入内存的数据、压栈旧数据；
    } else if (cpu->icode == I_POPQ || cpu->icode == I_RET) {
        cpu->valA = cpu->reg[RSP];//读旧栈顶地址，访存->valm
    }
    //valb
    if (cpu->icode == I_ALU || cpu->icode == I_RMMOVQ ||//同样显式
        cpu->icode == I_MRMOVQ) { //取rB为操作数或基址
        cpu->valB = cpu->reg[cpu->rB];
    } else if (cpu->icode == I_PUSHQ || cpu->icode == I_POPQ ||
               cpu->icode == I_CALL || cpu->icode == I_RET) {
        cpu->valB = cpu->reg[RSP];////隐式读取 RSP为valb，exe算新栈顶
    }
    //irmovq和jmp不需要读寄存器
}

//vale是exe输出，只有 OPq 更新条件码
void execute(CPU *cpu)
{
    /* TODO: 选择 ALU 操作数并计算 valE。OPq 更新 ZF、SF、OF。
       条件传送和跳转使用 check_cond 计算 cnd。使用无符号运算实现 64 位回绕。 */

    //加法、其他算术、cc、条件传送、内存地址计算、栈
       if (cpu->icode == I_ALU) {
        // 结果写回 rB
        switch (cpu->ifun) {
        case 0:  // addq
            cpu->valE = cpu->valB + cpu->valA;//vale后面写回rb；
            break;
        case 1:  // subq //被减数=目的寄存器，合并4个case；
            cpu->valE = cpu->valB - cpu->valA;
            break;
        case 2:  // andq：对应位1结果位1
            cpu->valE = cpu->valB & cpu->valA;
            break;
        case 3:  // xorq：对应位不同，结果位为 1
            cpu->valE = cpu->valB ^ cpu->valA;
            break;
        }

        
        cpu->zf = (cpu->valE == 0);
        cpu->sf = cpu->valE >> 63;//取符号位
        const int signA = cpu->valA >> 63;
        const int signB = cpu->valB >> 63;
        if (cpu->ifun == 0) {  
            // addq同号相加，结果变号才溢出
            cpu->of = (signA == signB) && (cpu->sf != signB);
        } else if (cpu->ifun == 1) {  // subq
            // subq异号相减，结果与被减数 valB 的符号不同才溢
            cpu->of = (signA != signB) && (cpu->sf != signB);
        } else {
            // andq 和 xorq 没有算术溢出，清除上一条指令留下的 OF
            cpu->of = 0;
        }
    } else if (cpu->icode == I_IRMOVQ) {//保留cc
        cpu->valE = cpu->valC;  //跳转目标地址
    } else if (cpu->icode == I_RRMOVQ || cpu->icode == I_JMP) {
        // cmovq和jxx同一套条件判断  ifun=0 的 rrmovq 和 jmp 恒成立
        cpu->cnd = check_cond(cpu, cpu->ifun);//条件传送用cnd
        if (cpu->icode == I_RRMOVQ) {
            cpu->valE = cpu->valA;  // 寄存器传送需要准备写回值
        }
    } else if (cpu->icode == I_RMMOVQ || cpu->icode == I_MRMOVQ) {
        cpu->valE = cpu->valB + cpu->valC;//有效地址= 基址寄存器+偏移量；
    } else if (cpu->icode == I_PUSHQ || cpu->icode == I_CALL) {
        // 栈向低地址增长，不动cc
        cpu->valE = cpu->valB - 8; 
    } else if (cpu->icode == I_POPQ || cpu->icode == I_RET) {
        cpu->valE = cpu->valB + 8;  // 只计算新指针，旧栈顶仍保存在 valA
    }
}

//
void memory_stage(CPU *cpu)
{
    /* TODO: 根据指令访问内存。pushq 写入 valA，call 写入 valP。
       读取操作将结果写入 valM，使用 read_mem 和 write_mem 检查地址。 */

    cpu->valM = 0;
    //OPq/IRMOVQ/RRMOVQ/JXX/HALT/NOP不访存
    if (cpu->icode == I_RMMOVQ || cpu->icode == I_PUSHQ) { 
        write_mem(cpu, cpu->valE, 8, cpu->valA);//vala写入vale；rmmovq %rax, 8(%rbx)，左写右；vale新栈顶and内存写入地址；
    } else if (cpu->icode == I_CALL) {
        write_mem(cpu, cpu->valE, 8, cpu->valP);//栈顶保存返回地址valp
    } else if (cpu->icode == I_MRMOVQ) {
        cpu->valM = read_mem(cpu, cpu->valE, 8);//读内存写入
    } else if (cpu->icode == I_POPQ || cpu->icode == I_RET) {
        cpu->valM = read_mem(cpu, cpu->valA, 8);//读旧栈顶
        //只有后三类重新赋值valm
    }
}

// 先提交 valE，再提交从内存读出的 valM
void write_back(CPU *cpu)
{
    /* TODO: 选择 dstE、dstM 并写入寄存器。
       若两者均为 RSP，valM 应覆盖 valE。 */

    //E通路写回
    if (cpu->icode == I_ALU || cpu->icode == I_IRMOVQ || //无条件写回
        (cpu->icode == I_RRMOVQ && cpu->cnd)) {  //rrmovq一定写，cmovq cnd=1写
        cpu->reg[cpu->rB] = cpu->valE; //否则reg[rb]不更新
    } else if (cpu->icode == I_PUSHQ || cpu->icode == I_POPQ ||
               cpu->icode == I_CALL || cpu->icode == I_RET) {
        cpu->reg[RSP] = cpu->valE;//写回新栈顶
    }
    //M通路
    if (cpu->icode == I_MRMOVQ || cpu->icode == I_POPQ) { //内存读出值在valm，写ra寄存器；
        cpu->reg[cpu->rA] = cpu->valM;
    }
}

// 6. 更新 PC。框架只在状态仍为 AOK 时调用。
void update_pc(CPU *cpu)
{
    /* TODO: 按 call、条件跳转、ret 或顺序执行选择下一条指令的地址。 */

    if (cpu->icode == I_CALL || (cpu->icode == I_JMP && cpu->cnd)) {
        cpu->pc = cpu->valC; //函数入口/cnd 成立跳转目标地址，否则valp
    } else if (cpu->icode == I_RET) {
        cpu->pc = cpu->valM;  // call 保存的返回地址，回调用点之后
    } else {
        cpu->pc = cpu->valP;//顺序执行
    }
}
