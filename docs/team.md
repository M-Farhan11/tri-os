# Team

| Member | Role |
|---|---|
| M-Farhan11 | Lead: builds the complete first version |
| Member 2 (name to be added) | Refinement and extensions |
| Member 3 (name to be added) | Refinement and extensions |

## Suggested areas after v1.0.0
| Area | Good first changes |
|---|---|
| Heap (`kernel/mm/`) | Best-fit search, `krealloc` |
| Assembly toolkit (`asmlib/`) | New math or string routines, each with a shell command |
| Shell (`kernel/shell/`) | New commands, tab completion, colour themes |
| File system (`kernel/fs/`) | Copy and rename commands, larger limits |
| Tests (`tests/`) | More cases for bad input |

## How to contribute
1. `git switch main && git pull`
2. `git switch -c feat/my-change`
3. Make the change, then run `make test`
4. Push, open a pull request, and merge once CI passes
