# Week 10, Day 3 — ISO 8583 Parser (C++17)

## Questions
1. A FIXED field contains only five bytes, but its specification requires six. Why is it unsafe to call substr(offset, 6) without first checking the remaining length? Describe a safe bounds check.
Because it can access to other objects in memory allocated nearby the bitmap, the prevent malicious activity like that firts you need to check the position is inside the wire and those bytes are also contain in the wire by `if (pos > wire.size() || count > wire.size() - pos)`

2. Why can `if (offset + length > wire.size())` be an unsafe bounds check when offset and length use std::size_t? Write an equivalent check that avoids integer overflow. 
offset + lenght can be so big that the value become small due to the overflow and pass. its better to check `count>wire.size() -pos)`

3. A function copies 24 incoming bytes into char buffer[16]. Explain the memory-safety violation and how memory corruption might, under some
conditions, lead to arbitrary code execution. Name one coding-level defense.
Since the incoming bytes are more than the space in the buffer there is an overflow, which lead an undefined behavior and compromise the code, informaion, etc. a good check is cj¿heck the size of the information before wiritte it or use std::string thouse containrse resize automatically and do not compromised the memory

4. A parser allocates `std::vector<char> buffer(32)` and then calls std::memcpy(buffer.data(), input, declared_length), where declared_length comes from the incoming message. Identify the buffer overflow risk and explain which checks must happen before the copy.
if `declared_length` is shorter than the length of the message the copy writte past the allocation. That can damage other objects or the memory allocator’s own records, leading to a crash, corrupted data or a path to code execution. Before coping the values we must confirm the length is shorter or equal to 32

5. A developer writes `std::printf(received_text)` to log an ISO 8583 field. Explain how an attacker could abuse this format-string injection mistake. Why is `std::printf("%s", received_text)` safer, and what additional precautions are needed when logging untrusted strings?
A attacker can include directives that read memory the program never meant to show, or in some cases write to memory. Controling the format so the data is just printed and avoid using shell.

## Results

Test project /workspace/parser/project/build
    Start 1: parser_fixed
1/5 Test #1: parser_fixed .....................   Passed    0.00 sec
    Start 2: parser_llvar
2/5 Test #2: parser_llvar .....................   Passed    0.00 sec
    Start 3: parser_lllvar
3/5 Test #3: parser_lllvar ....................   Passed    0.00 sec
    Start 4: parser_bitmap
4/5 Test #4: parser_bitmap ....................   Passed    0.00 sec
    Start 5: parser_message
5/5 Test #5: parser_message ...................   Passed    0.00 sec


100% tests passed, 0 tests failed out of 5

Total Test time (real) =   0.02 sec

