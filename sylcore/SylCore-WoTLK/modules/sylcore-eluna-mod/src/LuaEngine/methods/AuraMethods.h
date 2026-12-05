/*
* Copyright (C) 2010 - 2016 Eluna Lua Engine <http://emudevs.com/>
* This program is free software licensed under GPL version 3
* Please see the included DOCS/LICENSE.md for more information
*/

#ifndef AURAMETHODS_H
#define AURAMETHODS_H

/***
 * The persistent effect of a [Spell] that remains on a [Unit] after the [Spell]
 *   has been cast.
 *
 * As an example, if you cast a damage-over-time spell on a target, an [Aura] is
 *   put on the target that deals damage continuously.
 *
 * [Aura]s on your player are displayed in-game as a series of icons to the left
 *   of the mini-map.
 *
 * Inherits all methods from: none
 *
 * 
 * Need it in video format?
 * 
 * Focused information on [Aura]s can be found [Here](https://www.youtube.com/watch?v=5WGw_iJwO8c&list=PLn00-C6FvnFGIYcIAJ1zuCWz6O5S8eW47)
 *
 */
namespace LuaAura
{
    /**
     * Returns the [Unit] that casted the [Spell] that caused this [Aura] to be applied.
     *
     * Need it in video format?
     * 
     * Focused information on [Aura]s can be found [Here](https://youtu.be/5WGw_iJwO8c?si=zbE_5SEH5n7ebolU&t=104)
     *
     * @return [Unit] caster
     */
    int GetCaster(lua_State* L, Aura* aura)
    {
        Eluna::Push(L, aura->GetCaster());
        return 1;
    }

    /**
     * Returns the GUID of the [Unit] that casted the [Spell] that caused this [Aura] to be applied.
     *
     * Need it in video format?
     * 
     * Focused information on [Aura]s can be found [Here](https://youtu.be/5WGw_iJwO8c?si=O5NopORhnSNdA0pg&t=187)
     *
     * @return string caster_guid : the GUID of the Unit as a decimal string
     */
    int GetCasterGUID(lua_State* L, Aura* aura)
    {
        Eluna::Push(L, aura->GetCasterGUID());
        return 1;
    }

    /**
     * Returns the level of the [Unit] that casted the [Spell] that caused this [Aura] to be applied.
     *
     * Need it in video format?
     * 
     * Focused information on [Aura]s can be found [Here](https://youtu.be/5WGw_iJwO8c?si=ZR-zZgg3nGfIUFlS&t=269)
     *
     * @return uint32 caster_level
     */
    int GetCasterLevel(lua_State* L, Aura* aura)
    {
        Eluna::Push(L, aura->GetCaster()->GetLevel());
        return 1;
    }

    /**
     * Returns the amount of time left until the [Aura] expires.
     *
     * Need it in video format?
     * 
     * Focused information on [Aura]s can be found [Here](https://youtu.be/gqezUd0ECPM?si=Xd-ABD2lOF3vIfHl&t=147)
     *
     * @return int32 duration : amount of time left in milliseconds
     */
    int GetDuration(lua_State* L, Aura* aura)
    {
        Eluna::Push(L, aura->GetDuration());
        return 1;
    }

    /**
     * Returns the ID of the [Spell] that caused this [Aura] to be applied.
     *
     * Need it in video format?
     * 
     * Focused information on [Aura]s can be found [Here](https://youtu.be/5WGw_iJwO8c?si=0lOsFwPreswJx0dW&t=48)
     *
     * @return uint32 aura_id
     */
    int GetAuraId(lua_State* L, Aura* aura)
    {
        Eluna::Push(L, aura->GetId());
        return 1;
    }

    /**
     * Returns the amount of time this [Aura] lasts when applied.
     *
     * To determine how much time has passed since this Aura was applied,
     *   subtract the result of [Aura]:GetDuration from the result of this method.
     *
     * Need it in video format?
     * 
     * Focused information on [Aura]s can be found [Here](https://youtu.be/gqezUd0ECPM?si=WocmiSI7SM3GFz8t&t=66)
     *
     * @return int32 max_duration : the maximum duration of the Aura, in milliseconds
     */
    int GetMaxDuration(lua_State* L, Aura* aura)
    {
        Eluna::Push(L, aura->GetMaxDuration());
        return 1;
    }

    /**
     * Returns the number of times the [Aura] has "stacked".
     *
     * This is the same as the number displayed on the [Aura]'s icon in-game.
     *
     * Need it in video format?
     * 
     * Focused information on [Aura]s can be found [Here](https://youtu.be/gqezUd0ECPM?si=2O844yJwLdgUjElq&t=188)
     *
     * @return uint32 stack_amount
     */
    int GetStackAmount(lua_State* L, Aura* aura)
    {
        Eluna::Push(L, aura->GetStackAmount());
        return 1;
    }

    /**
     * Returns the [Unit] that the [Aura] has been applied to.
     *
     * Need it in video format?
     * 
     * Focused information on [Aura]s can be found [Here](https://youtu.be/5WGw_iJwO8c?si=H-Zk55_jeuBoTo-L&t=313)
     *
     * @return [Unit] owner
     */
    int GetOwner(lua_State* L, Aura* aura)
    {
        Eluna::Push(L, aura->GetOwner());
        return 1;
    }

    /**
     * Change the amount of time before the [Aura] expires.
     *
     * Need it in video format?
     *
     * Focused information on [Aura]s can be found [Here](https://youtu.be/gqezUd0ECPM?si=paWQ55ib8xQO9M4e&t=293)
     *
     * @param int32 duration : the new duration of the Aura, in milliseconds
     */
    int SetDuration(lua_State* L, Aura* aura)
    {
        int32 duration = Eluna::CHECKVAL<int32>(L, 2);
        aura->SetDuration(duration);
        return 0;
    }

    /**
     * Change the maximum amount of time before the [Aura] expires.
     *
     * This does not affect the current duration of the [Aura], but if the [Aura]
     *   is reset to the maximum duration, it will instead change to `duration`.
     *
     * Need it in video format?
     *
     * Focused information on [Aura]s can be found [Here](https://youtu.be/gqezUd0ECPM?si=f4Varii9XqON_Wcq&t=219)
     *
     * @param int32 duration : the new maximum duration of the Aura, in milliseconds
     */
    int SetMaxDuration(lua_State* L, Aura* aura)
    {
        int32 duration = Eluna::CHECKVAL<int32>(L, 2);
        aura->SetMaxDuration(duration);
        return 0;
    }

    /**
     * Change the amount of times the [Aura] has "stacked" on the [Unit].
     *
     * If `amount` is greater than or equal to the current number of stacks,
     *   then the [Aura] has its duration reset to the maximum duration.
     *
     * Need it in video format?
     *
     * Focused information on [Aura]s can be found [Here](https://youtu.be/gqezUd0ECPM?si=VpzPsL5WTVECrkKc&t=394)
     *
     * @param uint32 amount
     */
    int SetStackAmount(lua_State* L, Aura* aura)
    {
        uint8 amount = Eluna::CHECKVAL<uint8>(L, 2);
        aura->SetStackAmount(amount);
        return 0;
    }

    /**
     * Remove this [Aura] from the [Unit] it is applied to.
     *
     * Need it in video format?
     *
     * Focused information on [Aura]s can be found [Here](https://youtu.be/Xt9yc_O3U_4?si=vb5qvyZRQ1Qyjd_C&t=232)
     *
     */
    int Remove(lua_State* L, Aura* aura)
    {
        aura->Remove();
        Eluna::CHECKOBJ<ElunaObject>(L, 1)->Invalidate();
        return 0;
    }
};
#endif
