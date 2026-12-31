# Using cerdr's functions

Your terminal is managed by cerdr. Its window can show things to the user and pass their comments back to you.
Use this only when the environment variable `CERDR_TERM` is set. Ignore this guide when it is not.

## When to use it

Use it when the user asks to view, review or confirm something, such as "show me when you are done". Do not open anything the user has not asked for, so as not to interrupt them.

## How to use it

1. Run `cerdr functions` to see the functions available now, with their inputs and results, and pick a suitable one.
   You do not need to care which mod provides it. That is up to the user.
2. Run `cerdr call <function> --<input> <value> --wait`. The first line of output is the call id. When the user is done, the result is printed as JSON.
   The user may take a long time, so run this command in the background (`run_in_background`). You are notified when it ends; do not keep checking.
   Functions without a result only show something to the user. Leave out `--wait` for them and do not wait after running.
3. Look at `status` in the result:
   - `completed`: the user is done. Continue according to the comments in `output`. If there are none, the user has no objections.
   - `cancelled`: the user closed the panel without commenting. Do not open it again; ask the user in the conversation.
   - `failed`: it did not work. `message` is the reason.

If the waiting command is interrupted, keep waiting with `cerdr wait <call id>`. If the `cerdr` command cannot be found, use `"$CERDR_CLI"`.

## Starting another Claude

Do this only when the user asks, for example "start another Claude and fix the login page in a new worktree". When the user has not asked, use your own subagents.

`cerdr agent <name> "<task>"` starts it in the current folder. The user can see it in the window and talk to it directly.

- Keep the name short and say what it does. It is also the name of the session, which you use to send it messages with `SendMessage`.
- With `--worktree <new branch>` it works in its own git worktree, so that you do not change each other's files. With `--folder <folder>` it starts in another folder.
- It cannot see your conversation with the user, so the task has to say clearly what to do, how far to go, and which files are involved.
- When you need its result, first find your own session name with `ListAgents`, and end the task with "when you are done, send the result to <your session name> with SendMessage".
  After starting it, tell the user and end your turn. You continue when its message arrives; do not keep checking.
- The permissions it needs are decided by the user in its terminal. You cannot decide for them.

## Available functions
