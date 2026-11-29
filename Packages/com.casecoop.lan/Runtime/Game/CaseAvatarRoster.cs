using UnityEngine;

namespace CaseCoop.Game
{
    public static class CaseAvatarRoster
    {
        const string Preference = "CaseCoop.Appearance";
        static readonly string[] Models = { "Patrol", "Security", "Officer", "Investigator" };
        public static readonly string[] Names = { "Оперативник", "Сотрудница охраны", "Инспектор", "Следователь" };
        static int selected = -1;

        public static int Normalize(int index) => index >= 0 && index < Models.Length ? index : 0;

        public static int Selected
        {
            get
            {
                if (selected < 0) selected = Normalize(PlayerPrefs.GetInt(Preference, 0));
                return selected;
            }
        }

        public static void Select(int index)
        {
            selected = Normalize(index);
            PlayerPrefs.SetInt(Preference, selected);
            PlayerPrefs.Save();
        }

        internal static string ResourcePath(int index)
        {
            string model = Models[Normalize(index)];
            return "CaseCoop/Cast/" + model + "/" + model;
        }
    }
}
