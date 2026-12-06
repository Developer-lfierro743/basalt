// game_loop.bsl - a tiny headless game loop in pure stage-0 Basalt
// Frames feed a fixed-timestep accumulator (fraction); each tick steps
// the simulation (whole coords) and prints the state. No graphics:
// this is the shape of game logic in Basalt, minus the engine around it.

make constant STEP: fraction = 0.016

make function step_toward(pos: whole, target: whole) -> whole {
    if pos < target {
        return pos + 1
    } else if pos > target {
        return pos - 1
    } else {
        return pos
    }
}

make function distance(a: whole, b: whole) -> whole {
    if a >= b {
        return a - b
    } else {
        return b - a
    }
}

make main function {
    let player_x: whole = 10
    let player_y: whole = 5
    let enemy_x: whole = 0
    let enemy_y: whole = 0

    let acc: fraction = 0.0
    let frame_time: fraction = 0.05
    let tick: whole = 0
    let frame: whole = 0
    let caught: truth = false

    while frame < 4 {
        frame = frame + 1
        acc = acc + frame_time
        while acc >= STEP {
            acc = acc - STEP
            tick = tick + 1
            enemy_x = step_toward(enemy_x, player_x)
            enemy_y = step_toward(enemy_y, player_y)
            print "tick " + whole_to_text(tick) + " enemy (" + whole_to_text(enemy_x) + ", " + whole_to_text(enemy_y) + ")"
            if distance(enemy_x, player_x) == 0 and distance(enemy_y, player_y) == 0 and not caught {
                caught = true
                print "enemy caught the player"
            }
        }
    }

    print "done after tick " + whole_to_text(tick)
    print "leftover: " + fraction_to_text(acc)
}
