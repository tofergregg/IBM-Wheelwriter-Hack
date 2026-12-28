#include <iostream>

int main() {
    // Print a message to the console
    std::cout << "Hello, World!" << std::endl;

    int favoriteNumber;
    
    // Ask the user for input
    std::cout << "Enter your favorite number: ";
    std::cin >> favoriteNumber;

    // Display the input back to the user
    std::cout << "Your favorite number is " 
      << favoriteNumber << "!" << std::endl;

    return 0;
}
