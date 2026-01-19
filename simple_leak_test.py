#!/usr/bin/env python3
"""
简单的内存泄漏调用栈记录器
只记录发生泄漏时的调用栈，不生成复杂报表
"""

import subprocess
import sys
import os
import re
import json
from datetime import datetime

# ==================== 配置你的测试程序 ====================
TEST_PROGRAMS = [
    # 在这里写入你要测试的程序路径
    "./build/test/b_plus_tree_all_test",
    # 添加更多程序...
]

# 可选：为特定测试指定参数
TEST_ARGS = {
    # "./build/test/b_plus_tree_test": ["--gtest_filter=BPlusTreeTests.MyMixScaleTest"],
}
# ==================== 配置结束 ====================


def extract_stack_traces(content):
    """从 LeakSanitizer 输出中提取调用栈（只记录直接泄漏）"""
    stack_traces = []
    
    # 只匹配直接泄漏的模式
    direct_leak_pattern = r'Direct leak of (\d+) byte\(s\) in \d+ object\(s\) allocated from:'
    stack_frame_pattern = r'#(\d+) (0x[0-9a-f]+) in (.+?) (.+?):(\d+)'
    
    lines = content.split('\n')
    current_leak = None
    
    for line in lines:
        line = line.strip()
        
        # 只检测直接泄漏
        direct_match = re.search(direct_leak_pattern, line)
        if direct_match:
            size = int(direct_match.group(1))
            current_leak = {
                'type': 'Direct',
                'size': size,
                'stack': []
            }
            continue
        
        # 提取调用栈帧（只有在当前是直接泄漏时才记录）
        if current_leak is not None:
            frame_match = re.search(stack_frame_pattern, line)
            if frame_match:
                frame_info = {
                    'num': int(frame_match.group(1)),
                    'address': frame_match.group(2),
                    'function': frame_match.group(3),
                    'location': frame_match.group(4),
                    'line': int(frame_match.group(5))
                }
                current_leak['stack'].append(frame_info)
            elif line == "" and current_leak['stack']:
                # 空行表示当前泄漏结束
                stack_traces.append(current_leak)
                current_leak = None
    
    return stack_traces


def save_stack_traces(stack_traces, output_file):
    """保存调用栈到 JSON 文件"""
    timestamp = datetime.now().isoformat()
    
    # 构建 JSON 数据结构
    leak_data = {
        "timestamp": timestamp,
        "summary": {
            "total_direct_leaks": len(stack_traces),
            "total_leaked_bytes": sum(leak['size'] for leak in stack_traces)
        },
        "leaks": []
    }
    
    # 添加每个泄漏的详细信息
    for i, leak in enumerate(stack_traces, 1):
        leak_info = {
            "leak_id": i,
            "type": "direct",
            "size_bytes": leak['size'],
            "stack_trace": []
        }
        
        # 添加调用栈
        for frame in leak['stack']:
            frame_info = {
                "frame_number": frame['num'],
                "address": frame['address'],
                "function": frame['function'],
                "file": frame['location'],
                "line": frame['line']
            }
            leak_info["stack_trace"].append(frame_info)
        
        leak_data["leaks"].append(leak_info)
    
    # 保存为 JSON 文件
    with open(output_file, 'w', encoding='utf-8') as f:
        json.dump(leak_data, f, indent=2, ensure_ascii=False)
    
    return leak_data


def run_test(program_path):
    """运行单个测试程序"""
    print(f"运行: {program_path}")
    
    # 检查程序是否存在
    if not os.path.exists(program_path):
        print(f"❌ 程序不存在: {program_path}")
        return False
    
    # 设置环境变量
    env = os.environ.copy()
    env.update({
        'ASAN_OPTIONS': 'detect_leaks=1:abort_on_error=0',
        'LSAN_OPTIONS': 'verbosity=2:print_stacktrace=1'
    })
    
    # 构建命令
    cmd = [program_path]
    if program_path in TEST_ARGS:
        cmd.extend(TEST_ARGS[program_path])
    
    try:
        # 运行程序
        process = subprocess.run(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            env=env,
            timeout=300  # 5分钟超时
        )
        
        output = process.stdout
        
        # 检查是否有内存泄漏
        if 'LeakSanitizer: detected memory leaks' in output:
            print("🚨 检测到内存泄漏")
            
            # 提取调用栈
            stack_traces = extract_stack_traces(output)
            
            if stack_traces:
                # 生成输出文件名
                timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
                program_name = os.path.basename(program_path).replace('.', '_')
                stack_file = f"leak_trace_{program_name}_{timestamp}.json"
                
                # 保存调用栈
                leak_data = save_stack_traces(stack_traces, stack_file)
                
                print(f"📝 直接泄漏调用栈已保存到: {stack_file}")
                print(f"📊 发现 {len(stack_traces)} 个直接内存泄漏")
                
                # 显示简要信息
                total_bytes = leak_data["summary"]["total_leaked_bytes"]
                print(f"💾 直接泄漏总字节数: {total_bytes}")
                
                # 显示每个泄漏的简要信息
                for leak in leak_data["leaks"]:
                    root_frame = leak["stack_trace"][0] if leak["stack_trace"] else None
                    if root_frame:
                        print(f"  - 泄漏#{leak['leak_id']}: {leak['size_bytes']} bytes in {root_frame['function']}")
                
                return True
            else:
                print("⚠️  无法解析调用栈信息")
                return False
        else:
            print("✅ 未检测到内存泄漏")
            return True
            
    except subprocess.TimeoutExpired:
        print("⏰ 程序执行超时")
        return False
    except Exception as e:
        print(f"❌ 执行出错: {e}")
        return False


def main():
    """主函数"""
    print("🔍 开始直接内存泄漏调用栈检测")
    print(f"📅 {datetime.now().strftime('%Y-%m-%d %H:%M:%S')}")
    
    if not TEST_PROGRAMS:
        print("❌ 没有配置测试程序")
        print("💡 请在 TEST_PROGRAMS 中添加程序路径")
        return
    
    success_count = 0
    leak_count = 0
    
    for program in TEST_PROGRAMS:
        print(f"\n{'='*50}")
        result = run_test(program)
        if result:
            success_count += 1
    
    # 总结
    print(f"\n{'='*50}")
    print("📋 测试总结")
    print(f"✅ 成功运行: {success_count}/{len(TEST_PROGRAMS)}")
    
    # 列出生成的调用栈文件
    stack_files = [f for f in os.listdir('.') if f.startswith('leak_trace_') and f.endswith('.json')]
    if stack_files:
        print(f"📝 生成的直接泄漏 JSON 文件:")
        for f in sorted(stack_files):
            print(f"  - {f}")
    else:
        print("🎉 没有发现直接内存泄漏！")


if __name__ == "__main__":
    main()