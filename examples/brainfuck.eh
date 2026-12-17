\ Technically cells are "infinite";
\ for practical reasons (and because dynamic memory hasn't yet been added), cell is capped at 30k + 1 bytes
\ Similarly, the scope stack for loops is capped at a kilobyte for now.

\ Ideally, these will be manifest substitutions.
CELL_MAX 30000;
SCOPE_MAX 1024;
dp ; 
ip ;
sp ;
cell{29999}; 
scope[1023];

next_program() { \ If interpreting multiple files
  auto i;
  extrn ip, dp, sp, cell, scope, CELL_MAX, SCOPE_MAX;
  ip = 0;
  dp = 0;
  sp = 0;
  for(i = 0; i < CELL_MAX + 1; ++i) {
    \ There are 1024 cells total
    if (i < SCOPE_MAX){
      scope[i] = 0;
    }
    cell{i} = 0;
  }
}

next_action(s) { \ s is the next instruction symbol
  select (s) {
    case '>': return (0); \ Increment the data pointer by 1
    case '<': return (1); \ Decrement the data pointer by 1
    case '+': return (2); \ Increment the byte at the data pointer by 1 mod 256
    case '-': return (3); \ Decrement the byte at the data pointer by 1 mod 256
    case '.': return (4); \ Output the byte at the data pointer
    case ',': return (5); \ Accept a byte as input
    case '[': return (6); \ Loop block start: exit if dp is 0, else, increment ip
    case ']': return (7); \ Loop block end: jump back to start if dp is nonzero
    default: return (-1); \ Ignore
  }
}

interpret_interactive(){
  auto c, paren, act, instruction_buffer{29999};
  extrn dp, ip, sp, cell, scope, CELL_MAX;
  \ Just kill the interpreter when it needs to quit.

  while (1) {
    if (!instruction_buffer{ip}) {
      putchar('>');
      c = getchar();
      \ The newline character needs to be consumed.
      getchar();

      \ -1 gets ignored.
      act = next_action(c);
      if (act == -1) next;
      else instruction_buffer{ip} = act;
    }

    select (instruction_buffer{ip}) {
      case 0: dp += 1;
      case 1: dp -= 1;
      case 2: cell{dp} = cell{dp} + 1;
      case 3: cell{dp} = cell{dp} - 1;
      case 4: {putchar(cell{dp}); putchar('*n');}
      case 5: cell{dp} = getchar();
      case 6: {
        if (cell{dp} == 0) {
          paren = 1;
          \ Skip to ]
          \ -> ie, increment ip until we hit a 6
          \ or if we hit a null byte (ie. dp = 0 and start of a loop that'll never run).

          ip++;
          while (instruction_buffer{ip} && paren){
            if (instruction_buffer{ip} == 6) {paren++;}
            if (instruction_buffer{ip} == 7) {paren--;}
            ip++;
          };
          \ Break out of the loop by jumping to the next repl loop. 
          next;
        } else {
          \ Otherwise, cache the instruction pointer.
          \ -> the loop will get executed while it's being interpreted
          scope[sp++] = ip;
        }
      }
      case 7: {
        \ If we have a loop, jump back to the last cached instruction pointer.
        if (cell{dp} != 0) {
          ip = scope[sp - 1];
        } else {
          \ Otherwise, just decrement the scope pointer and proceed as normal.
          --sp;
        }
      }
    }
    ip++;
  }

  end: ;
}

\ NOTE: it will be easier if instead to use actual fat strings
\ For now, to get the interpreter up and running, this will
\ only return the data pointer.
parse_file(program) {
  \ strings are: data, size, capacity.
  auto fp, c, string[2];
  
  \ -1 is a "failed to allocate", so we just return NULL.
  if (init_string(&string) == -1) {
    goto end;
  }
  fp = fopen(program, "r");
  if (fp == 0) {
    goto end;
  }
  
  while ((c = fgetc(fp)) != -1) {
    \ This just strips comments to make it easier.
    if (next_action(c) != -1) {
      \ This is a string failure, which means we're OOM.
      \ The caller can decide what to do about memory issues.
      \ Return NULL.
      if ((push_char(&string, c)) == -1) {
        break;
      }
    }
  }
  
  end:
  return (string[0]);
}

interpret_static(program) {
  auto paren, act;
  extrn dp, ip, sp, cell, scope;

  while(program{ip}) {
    act = next_action(program{ip});
    select (act) {
      case 0: dp += 1;
      case 1: dp -= 1;
      case 2: cell{dp} = cell{dp} + 1;
      case 3: cell{dp} = cell{dp} - 1;
      case 4: {
        putchar(cell{dp}); putchar('*n');
      }
      case 5: cell{dp} = getchar();
      case 6: {
        if (cell{dp} == 0) {
          paren = 1;
          \ Skip to ending ]
          \ -> ie, increment ip until we hit a 6 or end of program
          ip++;
          while (program{ip} && paren){
            act = next_action(program{ip++});
            if (act == 6) {
                paren ++;
            }
            if (act == 7) {
                paren --;
            }
          }
          \ Break out of the loop by jumping to the next repl loop. 
          next;
        } else {
          \ Otherwise, cache the instruction pointer.
          \ -> the loop will get executed while it's being interpreted
          scope[sp++] = ip;
        }
      }
      case 7: {
        \ If we have a loop, jump back to the last cached instruction pointer.
        if (cell{dp} != 0) {
          ip = scope[sp - 1];
        } else {
          \ Otherwise, decrement the scope pointer and move the instruction pointer.
            --sp;
        }
      }
    }
    ip++;
  }
}

interpret_files(num_programs, programs){
  auto i, p;
  for (i = 0; i < num_programs; ++i) {
    p = parse_file(programs[i]);
    interpret_static(p);
    free(p);
    next_program();
  }
}

main(){
  \ TODO: this will need better handling or some form of dynamic memory.
  \ For now it's capped at 1024 files.
  auto i, args[1023];
  if (.Nargs() > 0) {
    \ Parse and interpret files.
    for (i=0; i < .Nargs() && i < 1024; ++i) {
      args[i] = .Arg(i);
    }
    interpret_files(.Nargs(), args);
  } else {
    \ Read bytes from stdin.
    interpret_interactive();
  }
}
